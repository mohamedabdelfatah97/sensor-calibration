// Native SDK stationary IMU probe. No ROS, option writes, or calibration writes.
#include <librealsense2/rs.hpp>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
using Clock = std::chrono::steady_clock;
struct Sample { double host_s, sensor_ms; long long utc_ns; unsigned long long frame; int domain; bool gyro; float x,y,z; };
struct Group { rs2::sensor sensor; std::vector<rs2::stream_profile> profiles; bool opened=false, started=false; };
int main(int argc, char** argv) {
 try {
    if(argc != 6) throw std::runtime_error("Usage: probe SERIAL GYRO_HZ ACCEL_HZ WARMUP_S RECORD_S (writes samples.csv in current directory)");
    const std::string serial=argv[1]; const int ghz=std::stoi(argv[2]), ahz=std::stoi(argv[3]), warm=std::stoi(argv[4]), dur=std::stoi(argv[5]);
    if(ghz<=0 || ahz<=0 || warm<0 || warm>120 || dur<5 || dur>300) throw std::runtime_error("Invalid arguments");
    std::ifstream existing("samples.csv"); if(existing.good()) throw std::runtime_error("samples.csv already exists; use fresh run directory");
    std::cout << std::setprecision(10) << "header_api_version=" << RS2_API_VERSION << '\n';
    rs2_error* err=nullptr; int runtime=rs2_get_api_version(&err); if(err){ std::string msg=rs2_get_error_message(err); rs2_free_error(err); throw std::runtime_error(msg); }
    std::cout << "runtime_api_version=" << runtime << '\n';
    if(runtime!=RS2_API_VERSION) throw std::runtime_error("SDK header/runtime version mismatch");
    rs2::context ctx;
    auto devices=ctx.query_devices(); std::vector<rs2::device> matches;
    for(auto d:devices) if(d.supports(RS2_CAMERA_INFO_SERIAL_NUMBER) && serial==d.get_info(RS2_CAMERA_INFO_SERIAL_NUMBER)) matches.push_back(d);
    if(matches.size()!=1) throw std::runtime_error("Expected exactly one device with requested serial");
    auto dev=matches.front();
    std::cout << "name=" << dev.get_info(RS2_CAMERA_INFO_NAME) << "\nserial=" << serial << "\nfirmware=" << dev.get_info(RS2_CAMERA_INFO_FIRMWARE_VERSION) << "\nrequested_gyro_hz=" << ghz << "\nrequested_accel_hz=" << ahz << "\nwarmup_s=" << warm << "\nrecord_s=" << dur << '\n';
    std::vector<Group> groups; int gcount=0, acount=0;
    for(auto sensor:dev.query_sensors()) {
        std::vector<rs2::stream_profile> chosen;
        for(auto p:sensor.get_stream_profiles()) {
            bool g=p.stream_type()==RS2_STREAM_GYRO, a=p.stream_type()==RS2_STREAM_ACCEL;
            if(p.format()!=RS2_FORMAT_MOTION_XYZ32F || !((g && p.fps()==ghz)||(a && p.fps()==ahz))) continue;
            chosen.push_back(p); if(g) ++gcount; else ++acount;
        }
        if(!chosen.empty()) groups.push_back(Group{sensor,chosen});
    }
    if(gcount!=1 || acount!=1) throw std::runtime_error("Requested profiles missing or ambiguous; no streaming started");
    for(auto &group:groups) {
        std::cout << "sensor=" << group.sensor.get_info(RS2_CAMERA_INFO_NAME) << '\n';
        try { if(group.sensor.supports(RS2_OPTION_ENABLE_MOTION_CORRECTION)) std::cout << "motion_correction=" << group.sensor.get_option(RS2_OPTION_ENABLE_MOTION_CORRECTION) << '\n'; else std::cout << "motion_correction=unsupported\n"; } catch(const std::exception& e){ std::cout << "motion_correction_read_error=" << e.what() << '\n'; }
        for(auto p:group.profiles) {
            std::cout << "profile=" << (p.stream_type()==RS2_STREAM_GYRO?"gyro":"accel") << ",index=" << p.stream_index() << ",fps=" << p.fps() << '\n';
            try { auto i=p.as<rs2::motion_stream_profile>().get_motion_intrinsics(); for(int r=0;r<3;r++) { std::cout << "intrinsics_row="; for(int c=0;c<4;c++) std::cout << i.data[r][c] << (c==3?'\n':','); } for(int r=0;r<3;r++) std::cout << "variance_axis=" << r << ',' << i.noise_variances[r] << ',' << i.bias_variances[r] << '\n'; } catch(const std::exception& e){ std::cout << "intrinsics_read_error=" << e.what() << '\n'; }
        }
    }
    std::vector<Sample> samples; samples.reserve(static_cast<size_t>(ghz+ahz)*(warm+dur+10)); std::mutex mutex; std::atomic<unsigned> callback_errors{0};
    auto origin=Clock::now(); double record_start=0, record_end=0; bool failed=false;
    auto elapsed=[&](){return std::chrono::duration<double>(Clock::now()-origin).count();};
    auto callback=[&](rs2::frame f){
        try { double host=elapsed(); auto utc=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            auto m=f.as<rs2::motion_frame>(); if(!m) {++callback_errors; return;} auto type=m.get_profile().stream_type(); if(type!=RS2_STREAM_GYRO && type!=RS2_STREAM_ACCEL){++callback_errors; return;}
            auto v=m.get_motion_data(); Sample s{host,m.get_timestamp(),utc,m.get_frame_number(),static_cast<int>(m.get_frame_timestamp_domain()),type==RS2_STREAM_GYRO,v.x,v.y,v.z};
            std::lock_guard<std::mutex> lock(mutex); samples.push_back(s);
        } catch(...) {++callback_errors;}
    };
    try {
        for(auto &g:groups){ g.sensor.open(g.profiles); g.opened=true; }
        for(auto &g:groups){ g.sensor.start(callback); g.started=true; }
        std::cout << "Warming up " << warm << " s\n" << std::flush;
        std::this_thread::sleep_for(std::chrono::seconds(warm)); record_start=elapsed();
        std::cout << "Recording " << dur << " s\n" << std::flush;
        std::this_thread::sleep_for(std::chrono::seconds(dur)); record_end=elapsed();
    } catch(const std::exception& e){std::cerr << "stream_error=" << e.what() << '\n'; failed=true;}
    for(auto it=groups.rbegin();it!=groups.rend();++it){ if(it->started) try{it->sensor.stop();}catch(const std::exception& e){std::cerr<<"stop_error="<<e.what()<<'\n'; failed=true;} if(it->opened) try{it->sensor.close();}catch(const std::exception& e){std::cerr<<"close_error="<<e.what()<<'\n'; failed=true;} }
    std::ofstream out("samples.csv"); if(!out) throw std::runtime_error("Cannot create samples.csv");
    out << "phase,stream,host_steady_s,host_utc_ns,sensor_timestamp_ms,timestamp_domain,frame_number,x,y,z\n" << std::setprecision(17);
    size_t gn=0,an=0; {std::lock_guard<std::mutex> lock(mutex); for(auto &s:samples){ bool rec=record_end>record_start && s.host_s>=record_start && s.host_s<record_end; if(rec){if(s.gyro)++gn;else ++an;} out << (rec?"record":(s.host_s<record_start?"warmup":"outside")) << ',' << (s.gyro?"gyro":"accel") << ',' << s.host_s << ',' << s.utc_ns << ',' << s.sensor_ms << ',' << s.domain << ',' << s.frame << ',' << s.x << ',' << s.y << ',' << s.z << '\n'; }}
    out.close(); if(!out) throw std::runtime_error("CSV write failed");
    std::cout << "record_start_host_s=" << record_start << "\nrecord_end_host_s=" << record_end << "\nrecord_gyro_count=" << gn << "\nrecord_accel_count=" << an << "\ncallback_errors=" << callback_errors << '\n';
    bool complete=!failed && callback_errors==0 && gn>0 && an>0; std::cout<<"capture_complete="<<(complete?"yes":"no")<<'\n'; return complete?0:2;
 } catch(const std::exception& e){std::cerr << "ERROR: " << e.what() << '\n'; return 1;}
}

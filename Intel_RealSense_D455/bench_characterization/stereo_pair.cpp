#include <librealsense2/rs.hpp>
#include <librealsense2/rs_advanced_mode.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using Clock = std::chrono::steady_clock;
static void save_pgm(const std::string& path, const rs2::video_frame& f, int bpp) {
    int w=f.get_width(), h=f.get_height(), stride=f.get_stride_in_bytes();
    if(w!=1280 || h!=720 || f.get_bytes_per_pixel()!=bpp || stride<w*bpp)
        throw std::runtime_error("Unexpected image layout");
    std::ofstream out(path,std::ios::binary);
    out << "P5\n" << w << " " << h << "\n" << (bpp==1?255:65535) << "\n";
    auto data=static_cast<const unsigned char*>(f.get_data());
    for(int y=0;y<h;++y){
        auto row=data+y*stride;
        if(bpp==1) out.write(reinterpret_cast<const char*>(row),w);
        else for(int x=0;x<w;++x){ uint16_t v; std::memcpy(&v,row+2*x,2); out.put(static_cast<char>(v>>8)); out.put(static_cast<char>(v&255)); }
    }
    if(!out) throw std::runtime_error("Failed to save "+path);
}
static void save_rgb(const std::string& path, const rs2::video_frame& f){
    int w=f.get_width(),h=f.get_height(),stride=f.get_stride_in_bytes();
    if(w!=1280||h!=720||f.get_bytes_per_pixel()!=3||stride<w*3) throw std::runtime_error("Unexpected color layout");
    std::ofstream out(path,std::ios::binary); out<<"P6\n"<<w<<" "<<h<<"\n255\n";
    auto data=static_cast<const unsigned char*>(f.get_data());
    for(int y=0;y<h;++y){ auto row=data+y*stride; out.write(reinterpret_cast<const char*>(row),w*3); }
    if(!out) throw std::runtime_error("Failed to save "+path);
}
static void intrinsics(std::ostream& out,const char* label,const rs2::stream_profile& p){
    auto v=p.as<rs2::video_stream_profile>(); auto k=v.get_intrinsics();
    out<<label<<" width="<<k.width<<" height="<<k.height<<" fps="<<p.fps()<<" format="<<rs2_format_to_string(p.format())<<" fx="<<k.fx<<" fy="<<k.fy<<" cx="<<k.ppx<<" cy="<<k.ppy<<" model="<<static_cast<int>(k.model)<<" coeffs=";
    for(auto c:k.coeffs)out<<c<<" ";out<<"\n";
}
static void extrinsics(std::ostream& out,const char* label,const rs2::stream_profile& a,const rs2::stream_profile& b){
    auto e=a.get_extrinsics_to(b);out<<label<<" rotation_column_major=";for(auto v:e.rotation)out<<v<<" ";out<<" translation_m=";for(auto v:e.translation)out<<v<<" ";out<<"\n";
}
static void options(std::ostream& out,rs2::depth_sensor& s){
    for(auto o:s.get_supported_options()){
        out<<rs2_option_to_string(o)<<" = ";try {out<<s.get_option(o);}catch(const std::exception& e){out<<"UNAVAILABLE: "<<e.what();}out<<"\n";
    }
}
static void frame_info(std::ostream& out,int n,const char* label,const rs2::frame& f){
    out<<n<<","<<label<<","<<f.get_frame_number()<<","<<f.get_timestamp()<<","<<static_cast<int>(f.get_frame_timestamp_domain());
    for(auto m:{RS2_FRAME_METADATA_ACTUAL_EXPOSURE,RS2_FRAME_METADATA_GAIN_LEVEL,RS2_FRAME_METADATA_FRAME_COUNTER}){out<<","; if(f.supports_frame_metadata(m))out<<f.get_frame_metadata(m);}out<<"\n";
}
int main(int argc,char** argv){
 try{
    if(argc!=3)throw std::runtime_error("Usage: stereo_pair SERIAL EXISTING_OUTPUT_DIR");
    const std::string serial=argv[1],dir=argv[2];
    rs2_error* err=nullptr; int runtime=rs2_get_api_version(&err);
    if(err){std::string msg=rs2_get_error_message(err);rs2_free_error(err);throw std::runtime_error(msg);}
    if(runtime!=25605||runtime!=RS2_API_VERSION)throw std::runtime_error("SDK mismatch; requires 2.56.5");
    rs2::context ctx; int matches=0;
    for(auto d:ctx.query_devices())if(d.supports(RS2_CAMERA_INFO_SERIAL_NUMBER)&&serial==d.get_info(RS2_CAMERA_INFO_SERIAL_NUMBER))++matches;
    if(matches!=1)throw std::runtime_error("Expected exactly one matching device");
    rs2::pipeline p(ctx);rs2::config c;c.disable_all_streams();c.enable_device(serial);
    c.enable_stream(RS2_STREAM_DEPTH,1280,720,RS2_FORMAT_Z16,30);
    c.enable_stream(RS2_STREAM_INFRARED,1,1280,720,RS2_FORMAT_Y8,30);
    c.enable_stream(RS2_STREAM_INFRARED,2,1280,720,RS2_FORMAT_Y8,30);
    c.enable_stream(RS2_STREAM_COLOR,1280,720,RS2_FORMAT_RGB8,30);
    auto active=p.start(c);auto dev=active.get_device();auto s=dev.first<rs2::depth_sensor>();
    if(serial!=dev.get_info(RS2_CAMERA_INFO_SERIAL_NUMBER))throw std::runtime_error("Wrong camera");
    auto dp=active.get_stream(RS2_STREAM_DEPTH),lp=active.get_stream(RS2_STREAM_INFRARED,1),rp=active.get_stream(RS2_STREAM_INFRARED,2),cp=active.get_stream(RS2_STREAM_COLOR);
    std::ofstream info(dir+"/stream_info.txt");if(!info)throw std::runtime_error("Cannot write output");info<<std::setprecision(17);
    info<<"serial="<<serial<<"\nfirmware="<<dev.get_info(RS2_CAMERA_INFO_FIRMWARE_VERSION)<<"\nsdk="<<runtime<<"\ndepth_scale_m="<<s.get_depth_scale()<<"\n";
    intrinsics(info,"depth",dp);intrinsics(info,"left_ir",lp);intrinsics(info,"right_ir",rp);intrinsics(info,"color",cp);
    extrinsics(info,"left_to_right",lp,rp);extrinsics(info,"depth_to_left",dp,lp);extrinsics(info,"depth_to_color",dp,cp);
    info<<"\nOPTIONS AT START\n";options(info,s);info.flush();
    std::cerr<<"30-second warmup; keep target and camera stationary.\n";
    auto start=Clock::now();auto next=start+std::chrono::seconds(30);int n=0;
    std::ofstream csv(dir+"/frames.csv");if(!csv)throw std::runtime_error("Cannot write frame metadata");csv<<std::setprecision(17)<<"sample,stream,frame_number,timestamp_ms,timestamp_domain,actual_exposure,gain,metadata_counter\n";
    while(n<5){
        auto fs=p.wait_for_frames(5000);auto d=fs.get_depth_frame();auto l=fs.get_infrared_frame(1);auto r=fs.get_infrared_frame(2);auto rgb=fs.get_color_frame();
        auto now=Clock::now();if(now-start>std::chrono::seconds(60))throw std::runtime_error("Capture deadline exceeded");
        if(now<next||!d||!l||!r||!rgb)continue;
        ++n;std::string stem=dir+"/sample_"+std::to_string(n);
        save_pgm(stem+"_left.pgm",l,1);save_pgm(stem+"_right.pgm",r,1);save_pgm(stem+"_depth_z16.pgm",d,2);save_rgb(stem+"_rgb.ppm",rgb);
        frame_info(csv,n,"left",l);frame_info(csv,n,"right",r);frame_info(csv,n,"depth",d);frame_info(csv,n,"rgb",rgb);csv.flush();
        std::cerr<<"Saved pair "<<n<<" / 5\n";next=now+std::chrono::seconds(1);
    }
    info<<"\nOPTIONS AFTER CAPTURE\n";options(info,s);
    try{rs400::advanced_mode adv(dev);if(adv&&adv.is_enabled()){auto t=adv.get_depth_table();info<<"disparityShift="<<t.disparityShift<<"\n";std::ofstream j(dir+"/advanced_readback.json");j<<adv.serialize_json();if(!j)throw std::runtime_error("JSON write failed");}}catch(const std::exception& e){info<<"Advanced readback unavailable: "<<e.what()<<"\n";}
    info<<"capture_complete=1\n";p.stop();return 0;
 }catch(const std::exception& e){std::cerr<<"ERROR: "<<e.what()<<"\n";return 1;}
}

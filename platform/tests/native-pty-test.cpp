// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "NativePty.h"
#include <chrono>
#include <ctime>
#include <iomanip>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif
using namespace Kwi::Platform;
using namespace std::chrono_literals;
namespace {
void check(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}
std::string path(const std::filesystem::path &p) {
    auto utf = p.u8string();
    return {reinterpret_cast<const char *>(utf.data()), utf.size()};
}
void reportGrid(int expectedColumns,int expectedRows) {
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO size{};
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &size)) std::exit(21);
    const int columns=size.srWindow.Right-size.srWindow.Left+1,rows=size.srWindow.Bottom-size.srWindow.Top+1;
#else
    winsize size{};
    if (ioctl(STDOUT_FILENO,TIOCGWINSZ,&size) < 0) std::exit(21);
    const int columns=size.ws_col,rows=size.ws_row;
#endif
    if(columns!=expectedColumns||rows!=expectedRows){std::cerr<<"Unexpected grid "<<columns<<"x"<<rows<<std::endl;std::exit(26);}
    std::cout << "GRID:" << columns << "x" << rows << "\n" << std::flush;
}
int child(int argc,char **argv) {
    if (argc != 5 || std::string(argv[2]) != "literal with spaces" || std::string(argv[3]) != "quote\"and\\"
        || std::string(argv[4]) != "" || !std::getenv("KWI_PTY_FIXTURE")) {
        std::cerr << "Invalid fixture arguments or environment; argc=" << argc << std::endl;
        return 20;
    }
#ifdef _WIN32
    DWORD inMode{}, outMode{};
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &inMode)
        || !GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &outMode)) {
        std::cerr << "Console mode unavailable: " << GetLastError() << std::endl;
        return 22;
    }
#else
    if (!isatty(0) || !isatty(1)) return 22;
#endif
    std::cout << "READY:" << std::getenv("KWI_PTY_FIXTURE") << "\n";
    reportGrid(100,30);
    std::string command;
    if (!std::getline(std::cin,command)) return 23;
    reportGrid(81,23);
    std::cout << "RESULT:" << command << "\n" << std::flush;
    return 37;
}
// The Windows console host may interleave its own CSI/OSC title and cursor
// updates inside a single child's text write. Check the rendered text rather
// than requiring an impossible contiguous raw stream on that backend.
std::string visibleOutput(const std::string &bytes) {
    std::string text;
    enum { Plain, Escape, Csi, Osc, OscEscape } state=Plain;
    for(unsigned char c:bytes) {
        switch(state) {
        case Plain: if(c==27)state=Escape;else if(c>=32||c=='\r'||c=='\n'||c=='\t')text+=char(c);break;
        case Escape: if(c=='[')state=Csi;else if(c==']')state=Osc;else state=Plain;break;
        case Csi: if(c>=0x40&&c<=0x7e)state=Plain;break;
        case Osc: if(c==7)state=Plain;else if(c==27)state=OscEscape;break;
        case OscEscape: state=c=='\\'?Plain:Osc;break;
        }
    }
    return text;
}
bool waitFor(NativePty &pty,std::string &output,const std::string &marker,bool exited = false) {
    const auto deadline = std::chrono::steady_clock::now()+8s;
    do {
        output += pty.read(256*1024);
        const auto state=pty.status();
        if (exited ? state.exited : visibleOutput(output).find(marker)!=std::string::npos) return true;
        if (!exited && state.exited) return false;
        if (output.size()>4*1024*1024) return false;
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now()<deadline);
    return false;
}
Launch setup(const char *program) {
    Launch launch;
    launch.executable=path(std::filesystem::absolute(program));
    launch.directory=path(std::filesystem::current_path());
    launch.environment={"KWI_PTY_FIXTURE=environment works","TERM=xterm-256color"};
#ifdef _WIN32
    if (auto *value=std::getenv("SystemRoot")) launch.environment.push_back(std::string("SystemRoot=")+value);
    if (auto *value=std::getenv("PATH")) launch.environment.push_back(std::string("PATH=")+value);
#endif
    return launch;
}
constexpr int BenchmarkLines=25000, BenchmarkTrials=7;
constexpr std::string_view BenchmarkLine="0123456789 abcdefghijklmnopqrstuvwxyz Native PTY benchmark output.\n";
int benchmarkChild(){
    std::cout<<"KWI_BENCH_READY\n"<<std::flush;
    std::string input;if(!std::getline(std::cin,input)||input!="go")return 24;
    std::cout<<"KWI_BENCH_ACK\n"<<std::flush;
    if(!std::getline(std::cin,input)||input!="stream")return 27;
    for(int i=0;i<BenchmarkLines;++i)std::cout<<BenchmarkLine;
    std::cout<<"KWI_BENCH_DONE\n"<<std::flush;
    return std::cout.good()?0:25;
}
double benchmarkCpuMs(){
#ifdef _WIN32
    FILETIME created{},exited{},kernel{},user{};
    if(!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user))return -1;
    ULARGE_INTEGER k{},u{};k.LowPart=kernel.dwLowDateTime;k.HighPart=kernel.dwHighDateTime;
    u.LowPart=user.dwLowDateTime;u.HighPart=user.dwHighDateTime;
    return double(k.QuadPart+u.QuadPart)/10000.0;
#else
    const auto cpu=std::clock();return cpu==std::clock_t(-1)?-1:1000.0*double(cpu)/CLOCKS_PER_SEC;
#endif
}
int benchmark(const char *program){
    using Clock=std::chrono::steady_clock;
    auto milliseconds=[](auto duration){return std::chrono::duration<double,std::milli>(duration).count();};
    auto launch=setup(program);launch.arguments={"--benchmark-child"};
    for(int trial=0;trial<=BenchmarkTrials;++trial){
        NativePty pty;std::string error,window;
        const auto cpuStart=benchmarkCpuMs();const auto begin=Clock::now();
        check(pty.start(launch,120,40,error),"Native benchmark start failed: "+error);
        auto deadline=begin+30s;std::size_t wireBytes=0;
        bool ready=false,ack=false,done=false;
        Clock::time_point readyAt,sendAt,ackAt,streamAt,doneAt;
        std::string pending;
        do {
            auto bytes=pty.read(256*1024);
            wireBytes+=bytes.size();window+=bytes;
            // Parse once per transport chunk plus a tiny previous overlap.
            // Preserve cross-boundary markers without rescanning scrollback.
            if(!bytes.empty()){
                const auto visible=visibleOutput(window);
                if(!ready&&visible.find("KWI_BENCH_READY")!=std::string::npos){
                    ready=true;readyAt=Clock::now();sendAt=readyAt;
#ifdef _WIN32
                    pending="go\r";
#else
                    pending="go\n";
#endif
                }
                if(ready&&!ack&&visible.find("KWI_BENCH_ACK")!=std::string::npos){
                    ack=true;ackAt=Clock::now();streamAt=ackAt;
#ifdef _WIN32
                    pending="stream\r";
#else
                    pending="stream\n";
#endif
                }
                if(ack&&!done&&visible.find("KWI_BENCH_DONE")!=std::string::npos){done=true;doneAt=Clock::now();}
                if(window.size()>512)window.erase(0,window.size()-512);
            }
            if(!pending.empty()){
                const auto accepted=pty.write(pending.data(),pending.size());
                pending.erase(0,accepted);
            }
            const auto status=pty.status();
            if(status.exited){check(done&&status.code==0&&!status.crashed,"Native benchmark child failed, status "+std::to_string(status.code));break;}
            if(bytes.empty())std::this_thread::sleep_for(1ms);
        }while(Clock::now()<deadline);
        check(ready&&ack&&done&&pty.status().exited,"Native benchmark timed out");
        const double elapsed=milliseconds(doneAt-streamAt),cpuEnd=benchmarkCpuMs();
        const double cpu=cpuStart<0||cpuEnd<0?-1:cpuEnd-cpuStart;
        if(trial==0)continue; // warm cache, then retain every measured trial
        std::cout<<std::fixed<<std::setprecision(3)
            <<"{\"trial\":"<<trial<<",\"startup_to_ready_ms\":"<<milliseconds(readyAt-begin)
            <<",\"roundtrip_to_ack_ms\":"<<milliseconds(ackAt-sendAt)
            <<",\"stream_to_done_ms\":"<<elapsed<<",\"child_payload_bytes\":"<<BenchmarkLine.size()*BenchmarkLines
            <<",\"drained_wire_bytes\":"<<wireBytes<<",\"parent_cpu_ms\":";
        if(cpu>=0)std::cout<<cpu;else std::cout<<"null";
        std::cout<<"}\n";
    }
    return 0;
}

}
int main(int argc,char **argv) {
    if (argc>1 && std::string(argv[1])=="--child") return child(argc,argv);
    if (argc>1 && std::string(argv[1])=="--benchmark-child") return benchmarkChild();
    if (argc>1 && std::string(argv[1])=="--linger") {
        std::cout<<"LINGER\n"<<std::flush;
        for (;;) std::this_thread::sleep_for(1s);
    }
    try {
        check(NativePty::supported(),"Native platform PTY missing");
        if(argc>1&&std::string(argv[1])=="--benchmark")return benchmark(argv[0]);
        check(NativePty::quoteWindowsArgument(L"") == L"\"\"","empty argument quoting");
        check(NativePty::quoteWindowsArgument(L"a\\") == L"\"a\\\\\"","trailing slash quoting");
        auto launch=setup(argv[0]);
        launch.arguments={"--child","literal with spaces","quote\"and\\",""};
        NativePty pty;
        std::string error,output;
        const bool started=pty.start(launch,100,30,error);
        check(started,"Launch failed: "+error);
        const bool ready=waitFor(pty,output,"GRID:100x30");
        check(ready && visibleOutput(output).find("READY:environment works")!=output.npos,"Initial grid, argument or environment error (child status "+std::to_string(pty.status().code)+"): "+output);
        check(pty.resize(81,23,error),"Resize failed: "+error);
        const std::string input="pty round trip\n";
#ifdef _WIN32
        const std::string windowsInput="pty round trip\r";
        check(pty.write(windowsInput.data(),windowsInput.size())==windowsInput.size(),"Input failed");
#else
        check(pty.write(input.data(),input.size())==input.size(),"Input failed");
#endif
        const bool done=waitFor(pty,output,"",true);
        check(done,"Completion timeout: "+output);
        // Child validates exact grid from the native OS API. ConPTY may repaint
        // the digits at a separate cursor coordinate, so do not require them
        // to be contiguous in the raw byte stream.
        check(visibleOutput(output).find("RESULT:pty round trip")!=output.npos,"Resize or terminal output failed: "+output);
        check(pty.status().code==37 && !pty.status().crashed,"Exit status not preserved");
        NativePty linger;
        launch.arguments={"--linger"}; output.clear();
        check(linger.start(launch,80,24,error),"Linger launch failed");
        check(waitFor(linger,output,"LINGER"),"Linger did not start");
        linger.close();
        check(waitFor(linger,output,"",true),"Close failed to reap child");
        NativePty missing;
        launch.executable+= ".missing";
        check(!missing.start(launch,80,24,error) && !error.empty(),"Missing executable accepted");
        std::cout<<"PTY lifecycle, quoted argv, environment, resize, exit, cancellation and error passed\n";
        return 0;
    } catch(const std::exception &e) { std::cerr<<e.what()<<"\n"; return 1; }
}

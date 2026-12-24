// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "NativePty.h"
#include <chrono>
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
void reportGrid() {
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO size{};
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &size)) std::exit(21);
    std::cout << "GRID:" << size.srWindow.Right-size.srWindow.Left+1 << "x" << size.srWindow.Bottom-size.srWindow.Top+1 << "\n";
#else
    winsize size{};
    if (ioctl(STDOUT_FILENO,TIOCGWINSZ,&size) < 0) std::exit(21);
    std::cout << "GRID:" << size.ws_col << "x" << size.ws_row << "\n";
#endif
    std::cout.flush();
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
    reportGrid();
    std::string command;
    if (!std::getline(std::cin,command)) return 23;
    reportGrid();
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
}
int main(int argc,char **argv) {
    if (argc>1 && std::string(argv[1])=="--child") return child(argc,argv);
    if (argc>1 && std::string(argv[1])=="--linger") {
        std::cout<<"LINGER\n"<<std::flush;
        for (;;) std::this_thread::sleep_for(1s);
    }
    try {
        check(NativePty::supported(),"Native platform PTY missing");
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
        check(visibleOutput(output).find("GRID:81x23")!=output.npos && visibleOutput(output).find("RESULT:pty round trip")!=output.npos,"Resize or terminal output failed: "+output);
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

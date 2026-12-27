#pragma once

// PCM16 mono, 48 kHz.
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <spawn.h>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char **environ;

namespace voice_audio {
using std::string;

inline bool valid_card(const string &card) {
    return !card.empty() && card.find_first_not_of(
        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==string::npos;
}

inline unsigned u16(const unsigned char *b) { return unsigned(b[0]) | (unsigned(b[1])<<8); }
inline unsigned u32(const unsigned char *b) { return u16(b) | (u16(b+2)<<16); }
inline bool wav(FILE *fp,int &rate,unsigned &bytes) {
    unsigned char h[16];
    if (fread(h,1,12,fp)!=12 || memcmp(h,"RIFF",4) || memcmp(h+8,"WAVE",4)) return false;
    bool fmt=false;
    while (fread(h,1,8,fp)==8) {
        unsigned size=u32(h+4);
        if (!memcmp(h,"data",4)) { bytes=size; return fmt && size && !(size%2); }
        if (!memcmp(h,"fmt ",4)) {
            if (size<16 || fread(h,1,16,fp)!=16) return false;
            rate=u32(h+4);
            if (u16(h)!=1 || u16(h+2)!=1 || u16(h+14)!=16 || (rate!=16000 && rate!=48000)) return false;
            fmt=true;
            size-=16;
        }
        if (fseek(fp,long(size)+(size&1),SEEK_CUR)) return false;
    }
    return false;
}

inline string uac(const string &card) {
    return " -q -D hw:CARD="+card+",DEV=0 -t raw -c 1 -f S16_LE -r 48000";
}
inline bool playback(const string &card,std::vector<int16_t> &audio,const char *name,bool verbose=true) {
    if (!valid_card(card)) return false;
    for (auto &v:audio) v/=2;
    if (verbose) std::cout<<"PLAY "<<name<<std::endl;
    string command="exec timeout 10 aplay"+uac(card);
    if (!verbose) command+=" >/dev/null 2>&1";
    FILE *fp=popen(command.c_str(),"w");
    if (!fp) return false;
    auto previous=signal(SIGPIPE,SIG_IGN);
    bool sent=fwrite(audio.data(),2,audio.size(),fp)==audio.size();
    int rc=pclose(fp);
    signal(SIGPIPE,previous);
    if (!sent || rc) {if (verbose) std::cerr<<"PLAYBACK_FAILED "<<name<<'\n'; return false;}
    if (verbose) std::cout<<"PLAYBACK_OK "<<name<<std::endl;
    return true;
}
inline bool prompt(const string &card,bool wake,bool verbose=true) {
    FILE *fp=fopen(wake?"prompts/wozai.wav":"prompts/haode.wav","rb");
    if (!fp) { if (verbose) std::cerr<<"Missing voice prompts.\n"; return false; }
    int rate=0;
    unsigned bytes=0;
    bool valid=wav(fp,rate,bytes) && rate==48000 && bytes<=3*96000;
    std::vector<int16_t> audio(valid?bytes/2:0);
    valid=valid && fread(audio.data(),2,audio.size(),fp)==audio.size();
    fclose(fp);
    return valid && playback(card,audio,wake?"我在":"好的",verbose);
}

// Give arecord its own buffered output so short SDK stalls don't block ALSA.
// Keep its PID to stop capture before playback without breaking a live pipe.
inline pid_t capture(const string &card,int &fd,bool verbose=true) {
    if (!valid_card(card)) return -1;
    int pair[2];
    if (socketpair(AF_UNIX,SOCK_STREAM,0,pair)) return -1;
    int bytes=192000; // about two seconds of PCM, subject to the kernel limit
    if (setsockopt(pair[1],SOL_SOCKET,SO_SNDBUF,&bytes,sizeof bytes) && verbose)
        perror("capture buffer");
    string command="exec arecord"+uac(card);
    char shell[]="/bin/sh", flag[]="-c";
    char *args[]={shell,flag,command.data(),nullptr};
    posix_spawn_file_actions_t actions;
    pid_t pid=-1;
    int err=posix_spawn_file_actions_init(&actions);
    if (!err) {
        err=posix_spawn_file_actions_addclose(&actions,pair[0]);
        // Only the demo should consume keyboard input.
        if (!err) err=posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0);
        if (!err && !verbose)
            err=posix_spawn_file_actions_addopen(&actions,STDERR_FILENO,"/dev/null",O_WRONLY,0);
        if (!err) err=posix_spawn_file_actions_adddup2(&actions,pair[1],STDOUT_FILENO);
        if (!err) err=posix_spawn_file_actions_addclose(&actions,pair[1]);
        if (!err) err=posix_spawn(&pid,shell,&actions,nullptr,args,environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(pair[1]);
    if (err) {
        close(pair[0]);
        if (verbose) std::cerr<<"CAPTURE_START_FAILED "<<strerror(err)<<std::endl;
        return -1;
    }
    fd=pair[0];
    return pid;
}

inline int stop_capture(pid_t pid,int fd) {
    using Clock=std::chrono::steady_clock;
    // Discard any queued audio and release the USB device before aplay.
    int status=0;
    kill(pid,SIGTERM);
    auto limit=Clock::now()+std::chrono::milliseconds(200);
    for (;;) {
        bool force=Clock::now()>=limit;
        if (force) kill(pid,SIGKILL);
        pid_t result=waitpid(pid,&status,force?0:WNOHANG);
        if (result==pid) break;
        if (result<0 && errno!=EINTR) { close(fd); return -1; }
        usleep(5000);
    }
    close(fd);
    return status;
}
}  // namespace voice_audio

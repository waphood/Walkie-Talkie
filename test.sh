#!/bin/sh
# Exercise the exact polling routine with a simulated endpoint on macOS/Linux.
set -eu
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat > "$d/test.cpp" <<'CPP'

#include <cassert>
#include <string>
using namespace std;
using BOOL=int;
#define TRUE 1
#define FAILED(x) ((x)<0)
struct Audio {bool mute=true,fail=false;
int GetMute(int*m){*m=mute;return fail?-1:0;}
int SetMute(bool b,void*){mute=b;return fail?-1:0;}
} fake,*audio=&fake;
bool live,bindingKey,blocked=true,armed=true,fault,pressedNow;
int key=86,deadline=1000;
int GetTickCount64(){return 1;}
bool down(int k){return k==key&&pressedNow;}
void refresh(){}
void save(const wchar_t*,wstring){}
CPP
sed -n '/^void tick()/,/^}/p' WalkieTalkie.cpp >> "$d/test.cpp"
cat >> "$d/test.cpp" <<'CPP'
int main(){
pressedNow=true; tick();assert(fake.mute);
pressedNow=false;tick();assert(fake.mute);
pressedNow=true;tick();assert(!fake.mute&&live);
pressedNow=false;tick();assert(fake.mute&&!live);
fake.mute=false;tick();assert(fake.mute);
bindingKey=true;pressedNow=true;tick();assert(fake.mute);
pressedNow=false;tick();pressedNow=true;tick();assert(live);
fake.fail=true;tick();assert(!live&&fault&&fake.mute);
}
CPP
c++ -std=c++17 "$d/test.cpp" -o "$d/test"
"$d/test"

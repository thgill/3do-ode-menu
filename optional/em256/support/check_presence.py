from pathlib import Path
import subprocess
root=Path(__file__).resolve().parents[3]
s=(root/'optional/em256/overlay/em256.c').read_text();fn=s[s.index('int em256_presence(void)'):s.index('static int em_mount(void)')]
prefix=r'''
#include <string.h>
#include <assert.h>
#include <stdint.h>
typedef int Item; typedef int32_t int32; typedef uint32_t uint32;
typedef struct {int dev_MaxUnitNum;} Device;
typedef struct {int io_Error,io_Actual;} IOReq;
typedef struct {void *iob_Buffer; int iob_Len;} Buf;
typedef struct {int ioi_Command,ioi_Unit;Buf ioi_Recv;} IOInfo;
#define CMD_STATUS 2
static Device device; static IOReq request;
static int mode,opens,deletes,closed,seen;
int FindAndOpenDevice(const char *s){assert(!strcmp(s,"xbus"));opens++;return 1;}
void *LookupItem(Item i){return i==1?(void*)&device:(void*)&request;}
int CloseItem(Item i){assert(i==1);closed++;return 0;}
int CreateIOReq(int a,int b,int c,int d){return mode==5?-1:2;}
int DeleteItem(Item i){assert(i==2);deletes++;return 0;}
int DoIO(Item i,IOInfo *io){
 uint32 *s=io->ioi_Recv.iob_Buffer;
 assert(i==2 && io->ioi_Command==CMD_STATUS);seen++;
 request.io_Error=mode==3?-1:0;request.io_Actual=mode==4?0:64;
 s[9]=io->ioi_Unit?0x20:0x10;s[10]=io->ioi_Unit?(mode==2?0x999:0x600):1;return 0;
}
'''
tail=r'''
int main(void){int m;for(m=0;m<7;m++){
 mode=m;opens=deletes=closed=seen=0;device.dev_MaxUnitNum=(m==0?0:(m==6?8:1));
 assert(em256_presence()==(m==0?0:(m==1?1:-1)));
 assert(opens==1&&closed==1);assert(deletes==((m==5||m==6)?0:1));
 if(m==6)assert(seen==0);
}return 0;}
'''
a=root/'build/em256/checks';a.mkdir(parents=True,exist_ok=True);(a/'presence-test.c').write_text(prefix+fn+tail)
subprocess.run(['cc','-Wall','-Wextra','-Werror','-Wno-unused-parameter',str(a/'presence-test.c'),'-o',str(a/'presence-test')],check=True)
subprocess.run([str(a/'presence-test')],check=True)
print('PASS: absence, presence, unknown peripheral, I/O failure, short status, request failure, invalid unit count; handles released')

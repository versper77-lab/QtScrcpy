#include <winsock2.h>
#include <windows.h>
#include <windns.h>
#include <cstdio>
#include <string>
#pragma comment(lib,"dnsapi")
static DWORD t0;
static std::string ports(PDNS_RECORD r,int st){std::string s="st="+std::to_string(st);for(auto*p=(PDNS_RECORDW)r;p;p=p->pNext)if(p->wType==DNS_TYPE_SRV)s+=" SRV:"+std::to_string(p->Data.SRV.wPort)+"/ttl"+std::to_string(p->dwTtl);else s+=" t"+std::to_string(p->wType);return s;}
static VOID WINAPI cb(DWORD st,PVOID c,PDNS_RECORD r){if(st!=ERROR_CANCELLED)printf("CHECK %5.1fs browse#%d %s\n",(GetTickCount()-t0)/1000.0,(int)(INT_PTR)c,ports(r,st).c_str());fflush(stdout);if(r)DnsRecordListFree(r,DnsFreeRecordList);}
int main(){t0=GetTickCount();static DNS_SERVICE_CANCEL cn[20];static DNS_SERVICE_BROWSE_REQUEST rq[20];
const wchar_t*inst=L"adb-2a8f71d4-AbCdEf._adb-tls-pairing._tcp.local";
struct{const char*n;DWORD o;}q[]={{"plain",0},{"bypass",DNS_QUERY_BYPASS_CACHE},{"mcast",DNS_QUERY_MULTICAST_ONLY},{"mcast+bypass",DNS_QUERY_MULTICAST_ONLY|DNS_QUERY_BYPASS_CACHE}};
for(int i=0;i<7;i++){rq[i].Version=DNS_QUERY_REQUEST_VERSION1;rq[i].QueryName=L"_adb-tls-pairing._tcp.local";rq[i].pBrowseCallback=cb;rq[i].pQueryContext=(PVOID)(INT_PTR)i;DnsServiceBrowse(&rq[i],&cn[i]);Sleep(1500);
if(i%2==0)for(auto&x:q){PDNS_RECORD r=nullptr;DWORD a=GetTickCount();DNS_STATUS s=DnsQuery_W(inst,DNS_TYPE_SRV,x.o,nullptr,&r,nullptr);printf("CHECK %5.1fs   %-13s %s (%lums)\n",(GetTickCount()-t0)/1000.0,x.n,ports(r,s).c_str(),GetTickCount()-a);fflush(stdout);if(r)DnsRecordListFree(r,DnsFreeRecordList);}
while(GetTickCount()-t0<(DWORD)(i+1)*6000)Sleep(50);DnsServiceBrowseCancel(&cn[i]);}
return 0;}

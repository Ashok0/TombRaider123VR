#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#pragma comment(lib,"dbghelp.lib")
static LONG CALLBACK OnCrash(EXCEPTION_POINTERS* e) {
    if(e->ExceptionRecord->ExceptionCode!=0xC0000005) return EXCEPTION_CONTINUE_SEARCH;
    HANDLE p=GetCurrentProcess();SymSetOptions(SYMOPT_LOAD_LINES);SymInitialize(p,nullptr,TRUE);CONTEXT c=*e->ContextRecord;
    STACKFRAME64 f{};f.AddrPC={c.Rip,0,AddrModeFlat};f.AddrFrame={c.Rbp,0,AddrModeFlat};f.AddrStack={c.Rsp,0,AddrModeFlat};
    std::printf("CRASH addr %llx access %llx\n",(unsigned long long)c.Rip,(unsigned long long)e->ExceptionRecord->ExceptionInformation[1]);
    for(int i=0;i<12 && StackWalk64(IMAGE_FILE_MACHINE_AMD64,p,GetCurrentThread(),&f,&c,nullptr,SymFunctionTableAccess64,SymGetModuleBase64,nullptr);++i) {
        char b[sizeof(SYMBOL_INFO)+256]{};auto* s=(SYMBOL_INFO*)b;s->SizeOfStruct=sizeof(SYMBOL_INFO);s->MaxNameLen=255;DWORD64 d=0;DWORD l=0;IMAGEHLP_LINE64 line{sizeof(line)};
        SymFromAddr(p,f.AddrPC.Offset,&d,s);bool ok=SymGetLineFromAddr64(p,f.AddrPC.Offset,&l,&line);std::printf("  %s %s:%lu\n",s->Name,ok?line.FileName:"?",ok?line.LineNumber:0);
    }
    std::fflush(stdout);TerminateProcess(p,99);return 0;
}
static auto* hooked=AddVectoredExceptionHandler(1,OnCrash);

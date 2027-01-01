// User-mode simulation. No driver handle, service, NVAPI or physical device.
#include <Windows.h>
#include <cstdio>
#include "nvpwr_ioctl.h"
using NTSTATUS=LONG;
#define NT_SUCCESS(x) ((x)>=0)
#define STATUS_SUCCESS 0L
#define STATUS_INVALID_DEVICE_STATE ((LONG)0xC0000184)
#define INVALID_POWER 0xFFFFFFFFu
#define NVPWR_LOG_ERROR(...) ((void)0)
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() 0
static int locks;
#define KeWaitForSingleObject(...) (++locks,0L)
#define KeReleaseMutex(...) (--locks)
static volatile ULONG g_Stage,g_LastNvStatus;
static volatile BOOLEAN g_Writing,g_RollingBack;
static NVPWR_RESULT g_Result;
static NTSTATUS QueryStatus(NVPWR_STATUS* s) {
    g_Stage=NvpwrStageSnapshot;
    s->UpperBoundary=123;
    RaiseException(STATUS_IN_PAGE_ERROR,0,0,nullptr);
    return 0;
}
static NTSTATUS SetPowerTarget(ULONG,ULONG scenario) {
    g_Stage=NvpwrStageBoardSet;
    g_Writing=TRUE;
    if(scenario==1) RaiseException(STATUS_ACCESS_VIOLATION,0,0,nullptr);
    g_Result.Status=-7;
    g_Result.Stage=g_Stage;
    g_Result.NvidiaStatus=12;
    g_RollingBack=TRUE;
    g_Stage=NvpwrStageEligibility;
    if(scenario==2) RaiseException(STATUS_DATATYPE_MISALIGNMENT,0,0,nullptr);
    if(scenario==3){g_LastNvStatus=17;return -8;}
    return 0;
}
static NTSTATUS RestoreStock(){return 0;}
#include "policy_request.h"
#define CHECK(x) do { if(!(x) || locks!=0){std::printf("FAIL line %d\n",__LINE__);return 1;} } while(0)
int main(){
    NVPWR_STATUS s{};
    CHECK(PolicyExceptionFilter(STATUS_BREAKPOINT)==EXCEPTION_CONTINUE_SEARCH);
    CHECK(PolicyExceptionFilter(STATUS_INTEGER_DIVIDE_BY_ZERO)==EXCEPTION_CONTINUE_SEARCH);
    CHECK(PolicyExceptionFilter(STATUS_GUARD_PAGE_VIOLATION)==EXCEPTION_EXECUTE_HANDLER);
    CHECK(RunPolicyRequest(0,&s,0,0)==0 && !s.UpperBoundary && s.QueryFaultStage==NvpwrStageSnapshot &&
        s.QueryException==STATUS_IN_PAGE_ERROR && s.State==NvpwrStateContextInvalid);
    CHECK(RunPolicyRequest(1,nullptr,0,1)<0 && g_Result.ExceptionCode==STATUS_ACCESS_VIOLATION &&
        g_Result.Stage==NvpwrStageBoardSet && g_Result.Rollback==NVPWR_ROLLBACK_UNSAFE);
    CHECK(RunPolicyRequest(1,nullptr,0,0)==STATUS_INVALID_DEVICE_STATE);
    CHECK(RunPolicyRequest(0,&s,0,0)==0 && s.LastOperation.ExceptionCode==STATUS_ACCESS_VIOLATION);
    CHECK(RunPolicyRequest(2,nullptr,0,0)==0);
    CHECK(RunPolicyRequest(1,nullptr,0,2)==-7 && g_Result.Rollback==NVPWR_ROLLBACK_FAILED &&
        g_Result.RollbackException==STATUS_DATATYPE_MISALIGNMENT && g_Result.RollbackStage==NvpwrStageEligibility);
    CHECK(RunPolicyRequest(2,nullptr,0,0)==0);
    CHECK(RunPolicyRequest(1,nullptr,0,3)==-7 && g_Result.NvidiaStatus==12 &&
        g_Result.RollbackStatus==-8 && g_Result.RollbackNvStatus==17);
    CHECK(RunPolicyRequest(2,nullptr,0,0)==0);
    CHECK(RunPolicyRequest(1,nullptr,0,4)==-7 && g_Result.Rollback==NVPWR_ROLLBACK_VERIFIED);
    std::puts("Policy request simulations passed.");
    return 0;
}

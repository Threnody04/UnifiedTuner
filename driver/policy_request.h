#pragma once
/* A query and any mutation share the mutex, including diagnostic snapshots.
   Never continue enumeration, retry a native call or dereference a faulted
   context after an exception. Debugger events are not hardware faults. */
static LONG PolicyExceptionFilter(ULONG code)
{
    switch (code) {
    case STATUS_ACCESS_VIOLATION:
    case STATUS_DATATYPE_MISALIGNMENT:
    case STATUS_GUARD_PAGE_VIOLATION:
    case STATUS_IN_PAGE_ERROR:
        return EXCEPTION_EXECUTE_HANDLER;
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
}

static NTSTATUS RunPolicyRequest(ULONG operation, NVPWR_STATUS* output, ULONG profile, ULONG target)
{
    NTSTATUS status;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    status = KeWaitForSingleObject(&g_OperationMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(status)) return status;
    if (operation == 1 && g_Result.Rollback >= NVPWR_ROLLBACK_FAILED) {
        KeReleaseMutex(&g_OperationMutex, FALSE);
        return STATUS_INVALID_DEVICE_STATE;
    }
    __try {
        g_Stage = NvpwrStageNone;
        g_Writing = FALSE;
        g_RollingBack = FALSE;
        if (operation) {
            RtlZeroMemory(&g_Result, sizeof(g_Result));
            g_Result.Operation = operation;
            g_LastNvStatus = 0;
        }
        __try {
            if (!operation) status = QueryStatus(output);
            else if (operation == 1) status = SetPowerTarget(profile, target);
            else status = RestoreStock();
        }
        __except (PolicyExceptionFilter(GetExceptionCode())) {
            status = GetExceptionCode();
            NVPWR_LOG_ERROR("Policy exception op=%lu stage=%lu rollback=%u code=0x%08X\n",
                operation, g_Stage, g_RollingBack, status);
            if (!operation) {
                RtlZeroMemory(output, sizeof(*output));
                output->Version = NVPWR_STATUS_VERSION;
                output->State = NvpwrStateContextInvalid;
                output->LastNtStatus = status;
                output->QueryFaultStage = g_Stage;
                output->QueryException = (ULONG)status;
                output->CurrentF7Value = output->PredictedF7 = INVALID_POWER;
                status = STATUS_SUCCESS; /* transport success, invalid snapshot */
            } else if (g_RollingBack) {
                g_Result.RollbackException = (ULONG)status;
            } else {
                g_Result.ExceptionCode = (ULONG)status;
                if (g_Writing) g_Result.Rollback = NVPWR_ROLLBACK_UNSAFE;
            }
        }
        if (!operation) {
            output->LastOperation = g_Result;
        } else if (g_RollingBack) {
            g_Result.RollbackStatus = status;
            g_Result.RollbackStage = NT_SUCCESS(status) ? NvpwrStageNone : g_Stage;
            g_Result.RollbackNvStatus = g_LastNvStatus;
            g_Result.Rollback = NT_SUCCESS(status) ? NVPWR_ROLLBACK_VERIFIED : NVPWR_ROLLBACK_FAILED;
            status = g_Result.Status; /* preserve the primary IOCTL failure */
        } else {
            g_Result.Status = status;
            if (operation == 2 && !NT_SUCCESS(status))
                g_Result.Rollback = NVPWR_ROLLBACK_UNSAFE;
            g_Result.Stage = NT_SUCCESS(status) ? NvpwrStageNone : g_Stage;
            g_Result.NvidiaStatus = g_LastNvStatus;
        }
    } __finally {
        KeReleaseMutex(&g_OperationMutex, FALSE);
    }
    return status;
}

#include "mcu_types.h"

const char *mcu_status_to_string(mcu_status_t status)
{
    switch (status) {
    case MCU_OK:                     return "OK";
    case MCU_ERR_INVALID_ARG:        return "INVALID_ARG";
    case MCU_ERR_BUFFER_TOO_SMALL:   return "BUFFER_TOO_SMALL";
    case MCU_ERR_BUFFER_OVERFLOW:    return "BUFFER_OVERFLOW";
    case MCU_ERR_CRC_MISMATCH:       return "CRC_MISMATCH";
    case MCU_ERR_AUTH_TAG_MISMATCH:  return "AUTH_TAG_MISMATCH";
    case MCU_ERR_BAD_SYNC:           return "BAD_SYNC";
    case MCU_ERR_BAD_VERSION:        return "BAD_VERSION";
    case MCU_ERR_UNKNOWN_MSG_TYPE:   return "UNKNOWN_MSG_TYPE";
    case MCU_ERR_SEQUENCE_OLD:       return "SEQUENCE_OLD";
    case MCU_ERR_SEQUENCE_DUPLICATE: return "SEQUENCE_DUPLICATE";
    case MCU_ERR_SEQUENCE_GAP:       return "SEQUENCE_GAP";
    case MCU_ERR_SESSION_NOT_READY:  return "SESSION_NOT_READY";
    case MCU_ERR_SESSION_EXPIRED:    return "SESSION_EXPIRED";
    case MCU_ERR_AUTH_FAILED:        return "AUTH_FAILED";
    case MCU_ERR_AUTH_LOCKED_OUT:    return "AUTH_LOCKED_OUT";
    case MCU_ERR_NOT_AUTHORIZED:     return "NOT_AUTHORIZED";
    case MCU_ERR_TIMEOUT:            return "TIMEOUT";
    case MCU_ERR_RETRY_EXHAUSTED:    return "RETRY_EXHAUSTED";
    case MCU_ERR_STATE_TRANSITION:   return "STATE_TRANSITION";
    case MCU_ERR_QUEUE_FULL:         return "QUEUE_FULL";
    case MCU_ERR_QUEUE_EMPTY:        return "QUEUE_EMPTY";
    case MCU_ERR_HARDWARE_FAULT:     return "HARDWARE_FAULT";
    case MCU_ERR_NOT_IMPLEMENTED:    return "NOT_IMPLEMENTED";
    case MCU_ERR_STORAGE_CORRUPT:    return "STORAGE_CORRUPT";
    default:                         return "UNKNOWN";
    }
}

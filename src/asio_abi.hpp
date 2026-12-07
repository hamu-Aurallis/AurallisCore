#pragma once
#include <unknwn.h>
#ifndef _MSC_VER
#pragma pack(push,4)
#endif
#include "iasiodrv.h"
#ifndef _MSC_VER
#pragma pack(pop)
#endif

#include <cstddef>
static_assert(sizeof(ASIOBufferInfo)==24 && offsetof(ASIOBufferInfo,buffers)==8);
static_assert(sizeof(ASIOIoFormat)==512 && offsetof(AsioTimeInfo,sampleRate)==24);

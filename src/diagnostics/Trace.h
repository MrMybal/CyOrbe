#pragma once

// The trace is on or off for the whole build. CyngineBuild defines CYINSIGHTLIB_ENABLED
// for every module, and this library follows it.
#ifndef CYORBE_TRACE_ENABLED
#if defined(CYINSIGHTLIB_ENABLED)
#define CYORBE_TRACE_ENABLED CYINSIGHTLIB_ENABLED
#else
#define CYORBE_TRACE_ENABLED 0
#endif
#endif

#if CYORBE_TRACE_ENABLED
#include <CyInsightLib/Macros.hpp>
#if !CYINSIGHTLIB_ENABLED
#error "CYORBE_TRACE requires CyInsightLib instrumentation to be enabled on the shared runtime target"
#endif
#define CYORBE_TRACE_SCOPE(name) CYI_SCOPE(name)
#define CYORBE_TRACE_LOG(level, category, message) CYI_LOG(level, category, message)
#define CYORBE_TRACE_THREAD(name) CYI_THREAD_NAME(name)
#define CYORBE_TRACE_VALUE(id, value) CYI_VALUE_SET(id, value)
#define CYORBE_TRACE_FRAME_BEGIN(id) CYI_FRAME_BEGIN(id)
#define CYORBE_TRACE_FRAME_END() CYI_FRAME_END()

namespace cyorbe::trace {
CYI_VALUE_DEFINE(EntityCount, "CyOrbe.World.Entities", "entities", UInt64);
CYI_VALUE_DEFINE(SystemCount, "CyOrbe.Scheduler.Systems", "systems", UInt64);
CYI_VALUE_DEFINE(WorkerCount, "CyOrbe.Scheduler.Workers", "workers", UInt64);
CYI_VALUE_DEFINE(PhaseIndex, "CyOrbe.Scheduler.Phase", "index", UInt64);
CYI_VALUE_DEFINE(SystemIndex, "CyOrbe.Scheduler.System", "index", UInt64);
CYI_VALUE_DEFINE(CommandCount, "CyOrbe.Commands.Count", "commands", UInt64);
CYI_VALUE_DEFINE(HierarchyLevels, "CyOrbe.Hierarchy.Levels", "levels", UInt64);
CYI_VALUE_DEFINE(TaskCount, "CyOrbe.Jobs.Tasks", "tasks", UInt64);
CYI_VALUE_DEFINE(ReplicationBytes, "CyOrbe.Replication.Bytes", "bytes", UInt64);
CYI_VALUE_DEFINE(MergedEntities, "CyOrbe.Streaming.MergedEntities", "entities", UInt64);
} // namespace cyorbe::trace
#else
// No SDK headers, metadata, runtime calls or argument evaluation in an OFF build.
#define CYORBE_TRACE_SCOPE(...) ((void)0)
#define CYORBE_TRACE_LOG(...) ((void)0)
#define CYORBE_TRACE_THREAD(...) ((void)0)
#define CYORBE_TRACE_VALUE(...) ((void)0)
#define CYORBE_TRACE_FRAME_BEGIN(...) ((void)0)
#define CYORBE_TRACE_FRAME_END(...) ((void)0)
#endif

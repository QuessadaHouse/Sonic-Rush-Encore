#pragma once
#include <memory>
#include <string>
struct NdsSessionCheckpoint;
using NdsSessionCheckpointPtr = std::shared_ptr<NdsSessionCheckpoint>;
NdsSessionCheckpointPtr nds_savestate_capture_session_checkpoint(std::string* error);
bool nds_savestate_restore_session_checkpoint(const NdsSessionCheckpointPtr& checkpoint,std::string* error);

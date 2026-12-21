// A webhook or La Marzocco save waits in a staged slot. Whoever refuses it
// (the control task, a lease the paddle cancelled, the network task), the
// result frees the slot; left taken, every later save would answer busy until
// a restart. Runs the real methods.
{
  const assert = require('assert').strict, {spawnSync} = require('child_process');
  const service = fs.readFileSync(
      path.join(sketchDir, 'network/OpenBrewByWeightNetworkService.inc'), 'utf8');
  const body = (signature) => {
    const start = service.indexOf(signature);
    assert(start >= 0, signature);
    return service.slice(start, service.indexOf('\n}', start) + 2);
  };
  const native = `
#include <cassert>
#include <initializer_list>
#include "OpenBrewByWeightDomain.h"
#include "OpenBrewByWeightTaskMutex.h"
#include "OpenBrewByWeightWebhook.h"
#include "machine/OpenBrewByWeightLaMarzoccoSettings.h"
using namespace openbrewbyweight;
struct OpenBrewByWeightNetwork {
  TaskMutex dataMux_;
  struct { uint32_t lastCommandRequestId = 0; CommandResultState lastCommandState{}; } status_;
  WebhookConfig stagedWebhook_;
  LaMarzoccoPersistedSettings stagedLaMarzocco_;
  uint32_t stagedPresetRequestId_ = 0, stagedWebhookRequestId_ = 0, stagedLaMarzoccoRequestId_ = 0;
  void clearStagedWebhook(uint32_t requestId);
  void clearStagedLaMarzocco(uint32_t requestId);
  void recordCommandResult(uint32_t requestId, CommandResultState state);
};
${body('void OpenBrewByWeightNetwork::clearStagedWebhook(')}
${body('void OpenBrewByWeightNetwork::clearStagedLaMarzocco(')}
${body('void OpenBrewByWeightNetwork::recordCommandResult(')}
int main() {
  for (const auto refusal : {CommandResultState::FAILED, CommandResultState::CANCELED}) {
    OpenBrewByWeightNetwork network;
    network.stagedWebhookRequestId_ = 7;
    network.stagedLaMarzoccoRequestId_ = 8;
    // Its own progress and another request's refusal leave a save staged.
    for (const auto state : {CommandResultState::QUEUED, CommandResultState::RESERVED}) {
      network.recordCommandResult(7, state);
      network.recordCommandResult(8, state);
    }
    network.recordCommandResult(9, refusal);
    assert(network.stagedWebhookRequestId_ == 7 && network.stagedLaMarzoccoRequestId_ == 8);
    network.recordCommandResult(7, refusal);
    assert(network.stagedWebhookRequestId_ == 0 && network.stagedLaMarzoccoRequestId_ == 8);
    network.recordCommandResult(8, refusal);
    assert(network.stagedLaMarzoccoRequestId_ == 0);
  }
}
`;
  const directory = path.resolve(sketchDir, '..', 'temp', 'ai_temp_staged_saves_contract');
  fs.mkdirSync(directory, {recursive: true});
  const binary = path.join(directory, 'staged-' + process.pid);
  try {
    const compiled = buildHostProgram(binary, native, ['-Wall', '-Wextra', '-Werror',
      '-DOPEN_BREW_BY_WEIGHT_HOST_TEST=1', '-I', sketchDir]);
    assert.equal(compiled.status, 0, compiled.error?.message || compiled.stderr);
    const run = spawnSync(binary, [], {encoding: 'utf8'});
    assert.equal(run.status, 0, run.error?.message || run.stderr);
  } finally { fs.rmSync(binary, {force: true}); }
}

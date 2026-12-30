#include "ui/ui_context.h"
#include "ui/strings.h"
#include "ui/ui_shared.h"
#include "ui/views/main_scene.h"
#include "ui/worker/worker.h"
#include <string.h>

#define OVERLAY_DURATION_FRAMES 120

extern UiContext uiContext;

void uiContextInit(UiContext *ctx, MainSceneData *main) {
  if (!ctx)
    return;
  memset(ctx, 0, sizeof(*ctx));
  ctx->main = main;
}

UiContext *uiGetContext(void) { return &uiContext; }

void uiPollWorker(void) {
  UiContext *ctx = &uiContext;
  MainSceneData *d = ctx->main;
  if (workerGetState() != WorkerState_Done)
    return;

  WorkerResult result;
  if (!workerTakeResult(&result))
    return;

  if (result.message[0])
    showOSD(result.message, OVERLAY_DURATION_FRAMES);

  if (result.type == WorkerJob_InitList) {
    // Let the main scene restore the last launched title on its first update.
    ctx->listUpdating = 0;
  } else if (result.listChanged && d) {
    mainSceneRebuildFromBackends(d);
    ctx->listUpdating = 0;
  }

  if (result.type == WorkerJob_Rescan && ctx->pendingSaveAfterRescan) {
    ctx->pendingSaveAfterRescan = 0;
    if (workerRequest(WorkerJob_SaveConfig) != 0)
      showOSD(uiStr(UI_STR_FAILED_SAVE_CONFIG), OVERLAY_DURATION_FRAMES);
  }
}

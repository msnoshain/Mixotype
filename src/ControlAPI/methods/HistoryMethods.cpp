#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../App/ProjectManager.h"

// history.* - undo / redo. Shares the snapshot-based undo stack with the UI
// (Ctrl+Z/Y), so an AI agent and a human can undo each other's edits - part
// of the "human and AI on the same project" product promise. undo()/redo()
// are idempotent when the stack is empty (return true, nothing to do);
// canUndo/canRedo let the client query the state beforehand.
namespace
{
    class UndoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            ctx.projectManager.undo();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class RedoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            ctx.projectManager.redo();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class CanUndoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            return ctx.projectManager.canUndo();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class CanRedoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            return ctx.projectManager.canRedo();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };
}

void registerHistoryMethods(MethodRegistry& registry)
{
    registry.add<UndoMethod>("history.undo");
    registry.add<RedoMethod>("history.redo");
    registry.add<CanUndoMethod>("history.canUndo");
    registry.add<CanRedoMethod>("history.canRedo");
}

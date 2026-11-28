#include "render_graph_frame.h"

#include <algorithm>
#include <utility>

namespace kpengine::render
{
    const char *RenderGraphPassOutcomeName(RenderGraphPassOutcome outcome) noexcept
    {
        switch (outcome)
        {
        case RenderGraphPassOutcome::NotInPlan: return "not_in_plan";
        case RenderGraphPassOutcome::Pending: return "pending";
        case RenderGraphPassOutcome::Executed: return "executed";
        case RenderGraphPassOutcome::Reused: return "reused";
        case RenderGraphPassOutcome::SkippedExternal: return "skipped_external";
        case RenderGraphPassOutcome::SkippedDependency: return "skipped_dependency";
        case RenderGraphPassOutcome::Failed: return "failed";
        }
        return "unknown";
    }

    RenderGraphFrame::RenderGraphFrame(const CompiledRenderGraph &graph)
        : graph_(&graph), outcomes_(graph.Passes().size(), RenderGraphPassOutcome::Pending)
    {
    }

    RenderGraphFrame::RenderGraphFrame(RenderGraphFrame &&other) noexcept
        : graph_(other.graph_), outcomes_(std::move(other.outcomes_)), cursor_(other.cursor_),
          renderer_executed_(other.renderer_executed_),
          external_executed_(other.external_executed_), finalized_(other.finalized_),
          required_failure_(other.required_failure_)
    {
        other.graph_ = nullptr;
        other.outcomes_.clear();
        other.cursor_ = 0;
        other.renderer_executed_ = false;
        other.external_executed_ = false;
        other.finalized_ = false;
        other.required_failure_ = false;
    }

    RenderGraphFrame &RenderGraphFrame::operator=(RenderGraphFrame &&other) noexcept
    {
        if (this != &other)
        {
            graph_ = other.graph_;
            outcomes_ = std::move(other.outcomes_);
            cursor_ = other.cursor_;
            renderer_executed_ = other.renderer_executed_;
            external_executed_ = other.external_executed_;
            finalized_ = other.finalized_;
            required_failure_ = other.required_failure_;

            other.graph_ = nullptr;
            other.outcomes_.clear();
            other.cursor_ = 0;
            other.renderer_executed_ = false;
            other.external_executed_ = false;
            other.finalized_ = false;
            other.required_failure_ = false;
        }
        return *this;
    }

    bool RenderGraphFrame::ExecuteRenderer(
        const std::function<bool(const CompiledRenderGraph::Pass &)> &executor)
    {
        if (!graph_ || finalized_ || renderer_executed_ || !executor)
        {
            return false;
        }
        // Independent work may continue, but outputs that consume a failed
        // producer are never recorded as successful.
        const std::vector<CompiledRenderGraph::Pass> &passes = graph_->Passes();
        while (cursor_ < passes.size())
        {
            const CompiledRenderGraph::Pass &pass = passes[cursor_];
            if (pass.owner == RenderGraphPassOwner::External)
            {
                break;
            }
            if (IsBlockedByFailedProducer(pass))
            {
                outcomes_[cursor_] = RenderGraphPassOutcome::SkippedDependency;
                required_failure_ = required_failure_ ||
                    pass.failure_policy == RenderGraphPassFailurePolicy::Required;
                ++cursor_;
                continue;
            }
            const bool succeeded = executor(pass);
            outcomes_[cursor_] = !succeeded ? RenderGraphPassOutcome::Failed
                : outcomes_[cursor_] == RenderGraphPassOutcome::Reused
                    ? RenderGraphPassOutcome::Reused : RenderGraphPassOutcome::Executed;
            if (!succeeded)
            {
                required_failure_ = required_failure_ ||
                    pass.failure_policy == RenderGraphPassFailurePolicy::Required;
            }
            ++cursor_;
        }
        if (cursor_ < passes.size() &&
            passes[cursor_].failure_policy == RenderGraphPassFailurePolicy::Required &&
            IsBlockedByFailedProducer(passes[cursor_]))
            required_failure_ = true;
        renderer_executed_ = true;
        return true;
    }

    bool RenderGraphFrame::ExecuteExternal(const std::function<bool()> &executor)
    {
        if (!graph_ || finalized_ || !renderer_executed_ || external_executed_ || !executor)
        {
            return false;
        }
        const std::vector<CompiledRenderGraph::Pass> &passes = graph_->Passes();
        if (cursor_ >= passes.size() || passes[cursor_].owner != RenderGraphPassOwner::External ||
            !passes[cursor_].terminal)
        {
            return false;
        }
        const CompiledRenderGraph::Pass &pass = passes[cursor_];
        if (IsBlockedByFailedProducer(pass))
        {
            outcomes_[cursor_] = RenderGraphPassOutcome::SkippedDependency;
            required_failure_ = required_failure_ ||
                pass.failure_policy == RenderGraphPassFailurePolicy::Required;
            external_executed_ = true;
            ++cursor_;
            return true;
        }
        const bool succeeded = executor();
        outcomes_[cursor_] = succeeded ? RenderGraphPassOutcome::Executed
                                       : RenderGraphPassOutcome::Failed;
        if (!succeeded)
        {
            required_failure_ = required_failure_ ||
                pass.failure_policy == RenderGraphPassFailurePolicy::Required;
        }
        external_executed_ = true;
        ++cursor_;
        return succeeded;
    }

    bool RenderGraphFrame::CanExecuteExternal() const noexcept
    {
        if (!graph_ || finalized_ || !renderer_executed_ || external_executed_ ||
            cursor_ >= graph_->Passes().size())
        {
            return false;
        }
        const CompiledRenderGraph::Pass &pass = graph_->Passes()[cursor_];
        return pass.owner == RenderGraphPassOwner::External && pass.terminal &&
               !IsBlockedByFailedProducer(pass);
    }

    bool RenderGraphFrame::Finalize(std::string &error)
    {
        error.clear();
        if (finalized_)
        {
            return true;
        }
        if (!graph_ || !renderer_executed_)
        {
            error = "A render graph frame cannot finalize before renderer execution.";
            return false;
        }
        const std::vector<CompiledRenderGraph::Pass> &passes = graph_->Passes();
        if (!external_executed_ && cursor_ < passes.size())
        {
            const CompiledRenderGraph::Pass &pass = passes[cursor_];
            if (pass.owner != RenderGraphPassOwner::External || !pass.terminal)
            {
                error = "A render graph frame did not reach its external terminal pass.";
                return false;
            }
            const bool blocked = IsBlockedByFailedProducer(pass);
            outcomes_[cursor_] = blocked ? RenderGraphPassOutcome::SkippedDependency
                                        : RenderGraphPassOutcome::SkippedExternal;
            required_failure_ = required_failure_ ||
                (blocked && pass.failure_policy == RenderGraphPassFailurePolicy::Required);
            ++cursor_;
        }
        if (cursor_ != passes.size())
        {
            error = "A render graph pass follows the external terminal pass.";
            return false;
        }
        for (std::size_t index = 0; index < passes.size(); ++index)
        {
            if (passes[index].failure_policy != RenderGraphPassFailurePolicy::Required)
            {
                continue;
            }
            const RenderGraphPassOutcome outcome = outcomes_[index];
            if (outcome == RenderGraphPassOutcome::Pending)
            {
                error = "A required render graph pass was not visited.";
                return false;
            }
        }
        finalized_ = true;
        return true;
    }

    RenderGraphPassOutcome RenderGraphFrame::GetOutcome(uint64_t user_key) const noexcept
    {
        if (!graph_)
        {
            return RenderGraphPassOutcome::NotInPlan;
        }
        const std::vector<CompiledRenderGraph::Pass> &passes = graph_->Passes();
        for (std::size_t index = 0; index < passes.size(); ++index)
        {
            if (passes[index].user_key.has_value() && *passes[index].user_key == user_key)
            {
                return outcomes_[index];
            }
        }
        return RenderGraphPassOutcome::NotInPlan;
    }

    RenderGraphPassOutcome RenderGraphFrame::GetOutcome(GraphPassId pass) const noexcept
    {
        if (!graph_ || pass.graph_id != graph_->GraphId()) return RenderGraphPassOutcome::NotInPlan;
        const auto &passes = graph_->Passes();
        for (std::size_t index = 0; index < passes.size(); ++index)
            if (passes[index].id == pass) return outcomes_[index];
        return RenderGraphPassOutcome::NotInPlan;
    }

    bool RenderGraphFrame::IsBlockedByFailedProducer(
        const CompiledRenderGraph::Pass &pass) const noexcept
    {
        return std::any_of(pass.dependencies.begin(), pass.dependencies.end(), [this](const auto &dependency) {
            if (!dependency.RequiresSuccess()) return false;
            const auto outcome = outcomes_[dependency.producer_index];
            return outcome == RenderGraphPassOutcome::Failed ||
                   outcome == RenderGraphPassOutcome::SkippedDependency;
        });
    }

    bool RenderGraphFrame::MarkReused(GraphPassId pass) noexcept
    {
        if (!graph_ || cursor_ >= graph_->Passes().size() ||
            graph_->Passes()[cursor_].id != pass || finalized_) return false;
        outcomes_[cursor_] = RenderGraphPassOutcome::Reused;
        return true;
    }
}

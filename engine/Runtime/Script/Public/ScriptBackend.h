#pragma once

namespace Ant::Script
{
    class ScriptContext;

    class IScriptBackend
    {
    public:
        virtual ~IScriptBackend() = default;

        virtual void OnCreate(ScriptContext& context) = 0;
        virtual void OnBeginPlay(ScriptContext& context) = 0;
        virtual void OnTick(ScriptContext& context, double deltaSeconds) = 0;
        virtual void OnEndPlay(ScriptContext& context) = 0;
        virtual void OnDestroy(ScriptContext& context) = 0;
    };
}

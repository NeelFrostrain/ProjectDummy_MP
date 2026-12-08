#pragma once

#include "Modules/ModuleManager.h"

class FDynamicInstanceModule : public IModuleInterface
{
public:
    virtual void StartupModule() override {}
    virtual void ShutdownModule() override {}
};

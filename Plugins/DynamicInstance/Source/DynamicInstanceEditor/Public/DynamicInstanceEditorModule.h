#pragma once

#include "Modules/ModuleManager.h"

class FDynamicInstanceEditorModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
};

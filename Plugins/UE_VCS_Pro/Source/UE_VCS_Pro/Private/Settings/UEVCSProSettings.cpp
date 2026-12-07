// Copyright CyronicStudio. All Rights Reserved.

#include "Settings/UEVCSProSettings.h"

UUEVCSProSettings::UUEVCSProSettings()
{
	DescriptionTemplates = {
		TEXT("[Feature] {ticket}: {summary}"),
		TEXT("[Bugfix] {ticket}: {summary}"),
		TEXT("[Refactor] {summary}"),
		TEXT("[Art] {summary}"),
		TEXT("[Audio] {summary}"),
		TEXT("[LevelDesign] {summary}"),
		TEXT("[Docs] {summary}")
	};
}

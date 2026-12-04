#pragma once
#include "EditorContext.h"

class SceneRenderer;

class RenderSettingsPanel
{
public:
	void renderImGui(EditorContext &context);

	SceneRenderer *scene_renderer = nullptr;
};
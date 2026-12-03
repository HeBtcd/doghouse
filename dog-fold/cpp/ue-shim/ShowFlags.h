#pragma once

struct FEngineShowFlags
{
	bool VisualizeBuffer = false;
	bool ShaderComplexity = false;
	bool Collision = false;
	bool Materials = true;
	bool Lighting = true;
	bool Game = true;
	bool HUD = true;

	void SetVisualizeBuffer(bool bEnable) { VisualizeBuffer = bEnable; }
	void SetShaderComplexity(bool bEnable) { ShaderComplexity = bEnable; }
	void SetCollision(bool bEnable) { Collision = bEnable; }
	void SetMaterials(bool bEnable) { Materials = bEnable; }
	void SetLighting(bool bEnable) { Lighting = bEnable; }
	void SetGame(bool bEnable) { Game = bEnable; }
	void SetHUD(bool bEnable) { HUD = bEnable; }
};

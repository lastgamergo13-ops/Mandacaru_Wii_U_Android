#include "Cafe/HW/Latte/Core/LatteConst.h"
#include "Cafe/HW/Latte/Core/LatteShaderAssembly.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerInstructions.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerInternal.h"
#include "Cafe/HW/Latte/Renderer/Renderer.h"

void LatteDecompiler_analyzeDataTypes(LatteDecompilerShaderContext* shaderContext)
{
	// determine default type
	if (shaderContext->analyzer.usesIntegerValues)
	{
		shaderContext->typeTracker.defaultDataType = LATTE_DECOMPILER_DTYPE_SIGNED_INT;
		shaderContext->typeTracker.genIntReg = true;
	}
	else
	{
		shaderContext->typeTracker.defaultDataType = LATTE_DECOMPILER_DTYPE_FLOAT;
		shaderContext->typeTracker.genFloatReg = true;
	}
	// determine register representation
	// an indexed write turns all GPRs into one dynamically indexed array, which crashes the Qualcomm shader compiler on
	// some shaders. Without indexed reads the written registers are only read by their own index, so they can stay separate
	// variables and the indexed write becomes a switch, emitted at the end of the instruction group
	if (shaderContext->analyzer.usesRelativeGPRWrite)
	{
		if (g_renderer && g_renderer->UseRelativeWriteSwitch() && !shaderContext->analyzer.usesRelativeGPRRead &&
			!shaderContext->analyzer.relativeGPRWriteNeedsArray)
			shaderContext->typeTracker.switchRelativeGPRWrites = true;
		else
			shaderContext->typeTracker.useArrayGPRs = true;
	}
}
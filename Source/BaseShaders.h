#pragma once

#include <string>

namespace InEngineShaders
{
    static const std::string gizmoFragment = R"(#version 410 core
        in vec4 tint;
        out vec4 result;
        void main() { result = tint; }
    )";
    static const std::string gizmoVertex = R"(#version 410 core
        layout(location=0) in vec3 clipXYZ;
        layout(location=1) in vec3 rgb;
        layout(location=2) in vec2 alphaW;
        uniform float useMesh;
        uniform mat4 clipTransform;
        uniform vec4 meshColor;
        out vec4 tint;
        void main() {
            if (useMesh > 0.5) {
                gl_Position = clipTransform * vec4(clipXYZ, 1.0);
                tint = meshColor;
            } else {
                gl_Position = vec4(clipXYZ, alphaW.y);
                tint = vec4(rgb, alphaW.x);
            }
        }
    )";

#pragma region BaseShader
	static const std::string baseFragment = R"(
		#version 410 core

		out vec4 FragColor;
  
		in vec2 TextureCoords;
		uniform sampler2D texture_albedo;

		void main()
		{
			FragColor = texture(texture_albedo, TextureCoords);
		} 
	)";

	static const std::string baseVertex = R"(#version 410 core

layout (location = 0) in vec3 aPos; 
layout (location = 1) in vec3 normal;
layout (location = 2) in vec2 texCoord;

uniform mat4 Projection;
uniform mat4 View;
uniform mat4 Model; 

out vec2 TextureCoords;

void main()
{
	gl_Position = Projection * View * Model * vec4(aPos.x, aPos.y, aPos.z, 1.0f);
	TextureCoords = texCoord; 
}
	)";
#pragma endregion Base Shader

#pragma region Debug Shader
	static const std::string debugFragment = R"(
	#version 410 core

	out vec4 FragColor;
  
  
	void main()
	{
		FragColor = vec4(1.0f, 0.0f, 0.0f, 1.0f);
	}
	)";

	static const std::string debugVertex = R"(
	#version 410 core

	layout (location = 0) in vec3 aPos; 

	uniform mat4 Projection;
	uniform mat4 View;
	uniform mat4 Model; 

	void main()
	{
		gl_Position = Projection * View * Model * vec4(aPos.x, aPos.y, aPos.z, 1.0f);
	}
	)";
#pragma endregion Debug Shader

	static const std::string newShaderTextFile = R"(#version 410 core
#ifdef VERTEX_PROGRAM

layout (location = 0) in vec3 aPos; 
layout (location = 1) in vec3 normal;
layout (location = 2) in vec2 texCoord;

uniform mat4 Projection;
uniform mat4 View;
uniform mat4 Model; 

out vec2 TextureCoords;

void main()
{
	gl_Position = Projection * View * Model * vec4(aPos.x, aPos.y, aPos.z, 1.0f);
	TextureCoords = texCoord; 
}

#endif
#ifdef FRAGMENT_PROGRAM

uniform sampler2D texture_albedo;

in vec2 TextureCoords;

out vec4 FragColor;

void main()
{
	FragColor = texture(texture_albedo, TextureCoords);
} 

#endif)";
}
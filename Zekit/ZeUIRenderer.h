#pragma once
/// @file ZeUIRenderer.h
/// @brief GL version of the UI renderer (counterpart of `Vk::VkUIRenderer`)
/// Consumes a `Kit::FrameCollector` display list, uploads vertices/indices to the GPU and draws;
/// requires a current GL context before `Init()`/`Draw()`.

#include <cstdint>

namespace Kit {
	class FrameCollector;

	class UIRenderer {
	public:
		UIRenderer() = default;
		~UIRenderer();

		UIRenderer(const UIRenderer&) = delete;
		UIRenderer& operator=(const UIRenderer&) = delete;

  /// @brief Creates program / VAO / VBO
  /// @pre A current GL context must exist when called (this class does no context management)
  /// @return false = shader compilation or linking failed
		bool Init();

  /// @brief Releases all GL objects
  /// @pre A current GL context must exist when called (otherwise objects of another context are deleted)
		void Shutdown();

  /// @brief Per frame: upload vertices + draw (must be in a current context and viewport already set)
		void Draw(const FrameCollector& fc, int fbWidth, int fbHeight);
	private:
		unsigned int prog_ = 0;        
		unsigned int vao_ = 0;
		unsigned int vbo_ = 0;
		long long    vboCapacity_ = 0;  
		int          locProj_ = -1;    

		int          locTex_ = -1;   // Location of sampler2D uTex
		int          locIsTex_ = -1;   // Location of int uIsTex
		int          locIsColor_ = -1;   // Location of int uIsColor (color glyphs: emoji)
	};
}
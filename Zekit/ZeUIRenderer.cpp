#include "pch.h"

#include "ZeUIRenderer.h"
#include "ZeFrameCollector.h"
#include "ZeGLProgram.h"
#include "include/ZeCanvasShaders.h"

#include "ZeGLApi.h"
#include "Mat4.h"
#include "include/ZeLog.h"

#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <map>
#include <string>

namespace Kit {
	namespace {

#if ZEKIT_GL_IS_GLES
		constexpr const char* kFsPrelude = "precision mediump float;\n";
#else
		constexpr const char* kFsPrelude = "";
		constexpr const char* kGlslLadder[] = {
			"#version 460 core\n",
			"#version 450 core\n",
			"#version 440 core\n",
			"#version 430 core\n",
			"#version 410 core\n",
			"#version 330 core\n",
		};
		constexpr int kGlslLadderVer[] = { 460, 450, 440, 430, 410, 330 };
		constexpr int kGlslLadderCount =
			static_cast<int>(sizeof(kGlslLadder) / sizeof(kGlslLadder[0]));

		std::string GlslLabel(int ver) {
			char buf[16];
			std::snprintf(buf, sizeof buf, "%d.%02d", ver / 100, ver % 100);
			return std::string(buf);
		}

		// GLSL version strings use two-digit minors ("4.50"); accept "4.5" too.
		bool ParseGlslVersion(const char* s, int& ver) {
			if (!s || !*s) return false;
			int major = 0, minor = 0;
			if (std::sscanf(s, "%d.%d", &major, &minor) != 2) return false;
			if (major < 0 || minor < 0) return false;
			if (minor < 10) minor *= 10;
			ver = major * 100 + minor;
			return ver > 0;
		}

		// Fallback when GL_SHADING_LANGUAGE_VERSION is unavailable:
		// derive the supported GLSL version from the OpenGL version.
		bool ParseGlVersionAsGlsl(const char* s, int& ver) {
			if (!s || !*s) return false;
			int major = 0, minor = 0;
			if (std::sscanf(s, "%d.%d", &major, &minor) != 2) return false;
			if (major >= 4) ver = 400 + minor * 10;
			else if (major == 3) {
				if (minor >= 3) ver = 330;
				else if (minor == 2) ver = 150;
				else if (minor == 1) ver = 140;
				else ver = 130;
			}
			else if (major == 2) ver = 120;
			else ver = 110;
			return ver > 0;
		}
#endif

		void BuildShaderPair(const char* versionLine, std::string& vs, std::string& fs) {
			vs = std::string(versionLine) + CanvasShaders::kVertexGlsl;
			fs = std::string(versionLine) + kFsPrelude + CanvasShaders::kFragmentGlsl;
		}

		void DumpFrameIfAsked(int W, int H) {
			static const char* prefix = std::getenv("ZEKIT_DUMP_PIXELS");
			if (!prefix || !*prefix || W <= 0 || H <= 0) return;
			static std::map<long long, int> dumped;
			const long long key = (static_cast<long long>(W) << 32) | static_cast<unsigned>(H);
			int& n = dumped[key];
			const int slot = n < 5 ? n : 5;
			++n;
			if (slot == 5 && (n % 15) != 0) return;

			std::vector<unsigned char> rgba(static_cast<size_t>(W) * H * 4);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			glPixelStorei(GL_PACK_ALIGNMENT, 4);

			char path[512];
			std::snprintf(path, sizeof path, "%s_%dx%d_%02d.ppm", prefix, W, H, slot);
			FILE* f = std::fopen(path, "wb");
			if (!f) return;
			std::fprintf(f, "P6\n%d %d\n255\n", W, H);
			for (int y = H - 1; y >= 0; --y) {
				const unsigned char* row = rgba.data() + static_cast<size_t>(y) * W * 4;
				for (int x = 0; x < W; ++x) std::fwrite(row + x * 4, 1, 3, f);
			}
			std::fclose(f);
		}
	}

	UIRenderer::~UIRenderer() { Shutdown(); };

	bool UIRenderer::Init() {
		if (prog_) return true;

		std::string vs, fs;
#if ZEKIT_GL_IS_GLES
		BuildShaderPair("#version 300 es\n", vs, fs);
		prog_ = GL::CompileProgram(vs.c_str(), fs.c_str());
#else
		// Negotiate the shader version up front instead of compiling a newer
		// version first and letting the driver fail: pick the highest ladder
		// entry <= what the driver reports.
		int supported = 0;
		bool haveVersion = ParseGlslVersion(
			reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION)), supported);
		if (!haveVersion) {
			haveVersion = ParseGlVersionAsGlsl(
				reinterpret_cast<const char*>(glGetString(GL_VERSION)), supported);
		}

		int firstTry = -1;
		if (haveVersion) {
			for (int i = 0; i < kGlslLadderCount; ++i) {
				if (supported >= kGlslLadderVer[i]) { firstTry = i; break; }
			}
		}

		int attempts = 0;
		int usedIdx = -1;
		const int firstTryIdx = (firstTry >= 0) ? firstTry : (haveVersion ? kGlslLadderCount - 1 : 0);
		auto TryVersion = [&](int idx) {
			++attempts;
			BuildShaderPair(kGlslLadder[idx], vs, fs);
			prog_ = GL::CompileProgram(vs.c_str(), fs.c_str());
			if (prog_) usedIdx = idx;
			return prog_ != 0;
		};

		if (firstTry >= 0) {
			if (!TryVersion(firstTry)) {
				ZEKIT_LOGW("gl", "GLSL %s shader failed; probing lower versions",
					GlslLabel(kGlslLadderVer[firstTry]).c_str());
				for (int i = firstTry + 1; i < kGlslLadderCount && !prog_; ++i) {
					if (TryVersion(i))
						ZEKIT_LOGW("gl", "GLSL downgraded to %s",
							GlslLabel(kGlslLadderVer[i]).c_str());
				}
			}
		} else {
			if (haveVersion) {
				ZEKIT_LOGW("gl", "GLSL %s is below the minimum 3.30; probing shader versions",
					GlslLabel(supported).c_str());
			} else {
				ZEKIT_LOGW("gl", "GLSL version negotiation failed; probing shader versions");
			}
			for (int i = firstTryIdx; i < kGlslLadderCount && !prog_; ++i) {
				if (!TryVersion(i)) continue;
				if (i != firstTryIdx)
					ZEKIT_LOGW("gl", "GLSL downgraded to %s",
						GlslLabel(kGlslLadderVer[i]).c_str());
			}
		}

		if (prog_) {
			const bool firstTryOk = (attempts == 1 && usedIdx == firstTryIdx);
			ZEKIT_LOGI("gl", "glslVersion=%s firstTryOk=%d fallbackCalls=%d",
				GlslLabel(kGlslLadderVer[usedIdx]).c_str(),
				firstTryOk ? 1 : 0, attempts - 1);
		} else {
			ZEKIT_LOGW("gl", "all candidate GLSL versions failed (requires GLSL 3.30 core or newer)");
		}
#endif
		if (!prog_) {
			return false;
		}

		locProj_ = glGetUniformLocation(prog_, "uProj");
		locTex_ = glGetUniformLocation(prog_, "uTex");
		locIsTex_ = glGetUniformLocation(prog_, "uIsTex");
		locIsColor_ = glGetUniformLocation(prog_, "uIsColor");

		glGenVertexArrays(1, &vao_);
		glGenBuffers(1, &vbo_);
		glBindVertexArray(vao_);
		glBindBuffer(GL_ARRAY_BUFFER, vbo_);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
			(void*)(2 * sizeof(float)));
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
			(void*)(6 * sizeof(float)));
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
			(void*)(8 * sizeof(float)));
		glEnableVertexAttribArray(4);
		glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
			(void*)(12 * sizeof(float)));
		glBindVertexArray(0);
		return true;
	}

	void UIRenderer::Shutdown() {
		if (vbo_) { glDeleteBuffers(1, &vbo_);      vbo_ = 0; }
		if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
		if (prog_) { glDeleteProgram(prog_);         prog_ = 0; }
		locProj_ = locTex_ = locIsTex_ = locIsColor_ = -1;
		vboCapacity_ = 0;
	}

	void UIRenderer::Draw(const FrameCollector& fc, int W, int H) {
		if (!prog_ || fc.Empty()) return;

		const Mat4 proj = Ortho(0.f, (float)W, (float)H, 0.f, -1.f, 1.f);

		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
#if defined(GL_MULTISAMPLE)
		glEnable(GL_MULTISAMPLE);
#endif
		glUseProgram(prog_);
		glUniformMatrix4fv(locProj_, 1, GL_FALSE, proj.data());
		glUniform1i(locTex_, 0);

		glBindVertexArray(vao_);
		glBindBuffer(GL_ARRAY_BUFFER, vbo_);

		const GLsizeiptr bytes = (GLsizeiptr)(fc.Vertices().size() * sizeof(UIVertex));
		if (bytes > vboCapacity_) {
			glBufferData(GL_ARRAY_BUFFER, bytes, fc.Vertices().data(), GL_DYNAMIC_DRAW);
			vboCapacity_ = bytes;
		}
		else {
			glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, fc.Vertices().data());
		}

		const uint32_t* idxBase = fc.Indices().data();

		for (const auto& b : fc.Batches()) {
			if (b.texture != 0) {
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(GL_TEXTURE_2D, b.texture);
				glUniform1i(locIsTex_, 1);
				if (locIsColor_ >= 0)
					glUniform1i(locIsColor_, b.isColor ? 1 : 0);
			}
			else {
				glUniform1i(locIsTex_, 0);
			}
			glDrawElements(GL_TRIANGLES, (GLsizei)b.indexCount,
				GL_UNSIGNED_INT, idxBase + b.indexOffset);
		}

		glBindVertexArray(0);
		glDisable(GL_BLEND);

		DumpFrameIfAsked(W, H);
	}

}

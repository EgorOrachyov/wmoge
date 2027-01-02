// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "dxc_internal.hpp"

#include "files_internal.hpp"

#include <wmoge/core/environment.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#if WG_PLATFORM_WINDOWS
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>

    #include <unknwn.h>
#endif

#include <dxc/dxcapi.h>

namespace wmoge::shader_tools {

    namespace {

        /**
         * @brief First version with shader model 6.6, Vulkan 1.3 and the options that the tool uses.
         * Outside Windows 1.7.2212 is needed. Older ones have another binary interface and also report 1.7.
         */
        constexpr UINT32 MIN_MAJOR = 1;
        constexpr UINT32 MIN_MINOR = 7;

#if WG_PLATFORM_WINDOWS
        constexpr const char* LIBRARY_NAME = "dxcompiler.dll";
        constexpr const char* SDK_FOLDER   = "Bin";
#elif WG_PLATFORM_MACOS
        constexpr const char* LIBRARY_NAME = "libdxcompiler.dylib";
        constexpr const char* SDK_FOLDER   = "lib";
#else
        constexpr const char* LIBRARY_NAME = "libdxcompiler.so";
        constexpr const char* SDK_FOLDER   = "lib";
#endif

        /** @brief Releases a COM object of DXC. */
        template<typename T>
        class ComPtr {
        public:
            ComPtr() = default;
            ~ComPtr() {
                if (m_object != nullptr) {
                    m_object->Release();
                }
            }

            ComPtr(const ComPtr&)            = delete;
            ComPtr& operator=(const ComPtr&) = delete;

            T* operator->() const { return m_object; }
            [[nodiscard]] T* get() const { return m_object; }

            /** @brief Receive one new reference. */
            [[nodiscard]] T** receive() { return &m_object; }

        private:
            T* m_object = nullptr;
        };

        template<typename T>
        [[nodiscard]] HRESULT create(void* function, const CLSID& id, ComPtr<T>& out_object) {
            return reinterpret_cast<DxcCreateInstanceProc>(function)(
                id,
                __uuidof(T),
                reinterpret_cast<void**>(out_object.receive())
            );
        }

        /**
         * @brief Serves the files that were read and hashed before. Lives on the stack of one compilation.
         *
         * DXC joins folders and names with different separators and compares the results as text, so `#pragma once`
         * fails for files that are reached in two ways. Their second copy is empty.
         */
        class IncludeHandler final : public IDxcIncludeHandler {
        public:
            IncludeHandler(IDxcUtils& utils, const std::vector<IncludeFile>& files)
                : m_utils(utils),
                  m_files(files),
                  m_is_loaded(files.size()) {}

            HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** out_source) override {
                const std::string path = to_utf8(std::filesystem::path(name));
                const auto file = std::find_if(m_files.begin(), m_files.end(), [&](const IncludeFile& candidate) {
                    return candidate.path == path;
                });
                if (file == m_files.end()) {
                    return E_FAIL;
                }

                const auto index  = static_cast<usize>(file - m_files.begin());
                const bool is_new = !m_is_loaded[index] || file->text.find("#pragma once") == std::string::npos;
                const std::string_view text = is_new ? std::string_view(file->text) : "\n";
                m_is_loaded[index]          = true;

                IDxcBlobEncoding* blob = nullptr;
                const HRESULT     result =
                    m_utils.CreateBlobFromPinned(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &blob);
                *out_source = blob;
                return result;
            }

            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out_object) override {
                *out_object = nullptr;
                return E_NOINTERFACE;
            }

            ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
            ULONG STDMETHODCALLTYPE Release() override { return 1; }

        private:
            IDxcUtils&                      m_utils;
            const std::vector<IncludeFile>& m_files;
            std::vector<bool>               m_is_loaded;
        };

        [[nodiscard]] std::string to_string(IDxcBlob* blob) {
            return {static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize()};
        }

        [[nodiscard]] std::filesystem::path find_library(const std::filesystem::path& path) {
            std::error_code error;
            if (!path.empty()) {
                return std::filesystem::is_directory(path, error) ? path / LIBRARY_NAME : path;
            }

#if WG_PLATFORM_WINDOWS
            char*  value = nullptr;
            size_t size  = 0;
            if (_dupenv_s(&value, &size, "VULKAN_SDK") != 0 || value == nullptr) {
                return {};
            }

            const std::filesystem::path sdk(value);
            std::free(value);
#else
            const char* const value = std::getenv("VULKAN_SDK");
            if (value == nullptr) {
                return {};
            }

            const std::filesystem::path sdk(value);
#endif
            return sdk.empty() ? sdk : sdk / SDK_FOLDER / LIBRARY_NAME;
        }

    } // namespace

    std::string DxcCompiler::load(const std::filesystem::path& path) {
        const std::string required =
            "DXC " + std::to_string(MIN_MAJOR) + "." + std::to_string(MIN_MINOR) + " or newer from the Vulkan SDK";
        const std::filesystem::path file = find_library(path);
        if (file.empty()) {
            return "compiling shaders needs " + required + ". Install it and set VULKAN_SDK, or pass --dxc";
        }

        auto library = platform::DynamicLibrary::load(to_utf8(file));
        if (!library) {
            return "cannot load " + to_utf8(file) + ". Compiling shaders needs " + required;
        }

        m_library = std::move(library).value();
        m_create  = m_library.find_symbol("DxcCreateInstance");
        if (m_create == nullptr) {
            return to_utf8(file) + " is not DXC";
        }

        if (const std::string error = query_version(); !error.empty()) {
            return to_utf8(file) + ": " + error + ", but compiling shaders needs " + required;
        }

        return {};
    }

    std::string DxcCompiler::query_version() {
        ComPtr<IDxcCompiler3>   compiler;
        ComPtr<IDxcVersionInfo> info;
        UINT32                  major = 0;
        UINT32                  minor = 0;
        if (FAILED(create(m_create, CLSID_DxcCompiler, compiler))
            || FAILED(compiler->QueryInterface(__uuidof(IDxcVersionInfo), reinterpret_cast<void**>(info.receive())))
            || FAILED(info->GetVersion(&major, &minor))) {
            return "unknown version";
        }

        m_version = "DXC " + std::to_string(major) + "." + std::to_string(minor);
        if (major < MIN_MAJOR || (major == MIN_MAJOR && minor < MIN_MINOR)) {
            return "found " + m_version;
        }

        ComPtr<IDxcVersionInfo2> commit;
        UINT32                   count = 0;
        char*                    hash  = nullptr;
        if (SUCCEEDED(compiler->QueryInterface(__uuidof(IDxcVersionInfo2), reinterpret_cast<void**>(commit.receive())))
            && SUCCEEDED(commit->GetCommitInfo(&count, &hash)) && hash != nullptr) {
            m_version += "." + std::to_string(count) + " (" + hash + ")";
            CoTaskMemFree(hash);
        }

        return {};
    }

    std::string
    DxcCompiler::compile(const DxcInput& input, const std::vector<IncludeFile>& includes, std::string& out_code) const {
        ComPtr<IDxcUtils>     utils;
        ComPtr<IDxcCompiler3> compiler;
        if (FAILED(create(m_create, CLSID_DxcUtils, utils)) || FAILED(create(m_create, CLSID_DxcCompiler, compiler))) {
            return input.file + ": error: cannot create the compiler";
        }

        std::vector<std::wstring> texts = {from_utf8(input.file).wstring()};
        for (const std::string& argument : input.arguments) {
            texts.push_back(from_utf8(argument).wstring());
        }

        std::vector<LPCWSTR> arguments;
        for (const std::wstring& text : texts) {
            arguments.push_back(text.c_str());
        }

        const DxcBuffer    source{.Ptr = input.source.data(), .Size = input.source.size(), .Encoding = DXC_CP_UTF8};
        IncludeHandler     handler(*utils.get(), includes);
        ComPtr<IDxcResult> result;
        HRESULT            status = compiler->Compile(
            &source,
            arguments.data(),
            static_cast<UINT32>(arguments.size()),
            &handler,
            __uuidof(IDxcResult),
            reinterpret_cast<void**>(result.receive())
        );
        if (FAILED(status) || FAILED(result->GetStatus(&status))) {
            return input.file + ": error: the compiler failed";
        }

        if (FAILED(status)) {
            ComPtr<IDxcBlobUtf8> errors;
            if (FAILED(result->GetOutput(
                    DXC_OUT_ERRORS,
                    __uuidof(IDxcBlobUtf8),
                    reinterpret_cast<void**>(errors.receive()),
                    nullptr
                ))
                || errors.get() == nullptr || errors->GetStringLength() == 0) {
                return input.file + ": error: the compiler failed without a message";
            }

            return {errors->GetStringPointer(), errors->GetStringLength()};
        }

        ComPtr<IDxcBlob> code;
        if (FAILED(
                result->GetOutput(DXC_OUT_OBJECT, __uuidof(IDxcBlob), reinterpret_cast<void**>(code.receive()), nullptr)
            )
            || code.get() == nullptr) {
            return input.file + ": error: the compiler returned no code";
        }

        out_code = to_string(code.get());
        return {};
    }

} // namespace wmoge::shader_tools

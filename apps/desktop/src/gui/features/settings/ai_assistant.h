/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#ifndef CROSSDESK_GUI_FEATURES_SETTINGS_AI_ASSISTANT_H_
#define CROSSDESK_GUI_FEATURES_SETTINGS_AI_ASSISTANT_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "config_center.h"

namespace crossdesk {

struct AiProviderInfo {
  std::string id;
  std::string display_name;
  std::vector<std::string> models;
  std::string default_base_url;
};

struct AiChatMessage {
  std::string role;       // "user", "assistant", "tool", "error"
  std::string content;
  std::string tool_name;  // populated when role == "tool"
};

struct AiToolResult {
  bool ok = true;
  nlohmann::json data = nlohmann::json::object();
  std::string summary;             // concise human-readable line for chat UI
  std::string image_base64_jpeg;   // optional screenshot image for vision LLMs
  int image_width = 0;
  int image_height = 0;
};

using AiToolExecutor = std::function<AiToolResult(const std::string& tool_name,
                                                  const nlohmann::json& args)>;
using AiMessageCallback = std::function<void(const AiChatMessage& msg)>;
using AiContinuePromptCallback =
    std::function<bool(int completed_steps, int max_steps)>;

struct AiModelFetchResult {
  bool ok = false;
  std::vector<std::string> models;
  std::string error;
  std::vector<std::string> live_models;
};

// Returns supported providers and fallback curated models (OpenAI, Claude, Gemini, Grok).
std::vector<AiProviderInfo> GetAiProviders();

// Fetches available chat models and, from the official Gemini API, Live models.
// Uses |api_key| and optional custom |base_url|. Safe to call on a worker thread.
AiModelFetchResult FetchAiProviderModels(const std::string& provider_id,
                                         const std::string& api_key,
                                         const std::string& base_url);

// Encodes an NV12 frame into a downscaled base64 JPEG suitable for vision LLMs.
bool EncodeNv12ToBase64Jpeg(const uint8_t* nv12_data, size_t nv12_size,
                            int width, int height, int max_edge,
                            std::string* base64_out, int* out_width,
                            int* out_height);

// Runs one user chat turn through an agentic tool-calling loop (up to max_steps)
// supporting OpenAI, Claude (Anthropic), Gemini (Google), and Grok (xAI).
// Safe to run on a background worker thread.
void RunAiAssistantTurn(const ConfigCenter::AiLlmConfig& config,
                        const std::string& session_context,
                        const std::vector<AiChatMessage>& history,
                        const std::string& user_prompt,
                        const AiToolExecutor& execute_tool,
                        const AiMessageCallback& on_message,
                        std::atomic<bool>* cancel_flag,
                        int max_steps = 12,
                        const AiContinuePromptCallback& ask_continue = nullptr);

}  // namespace crossdesk

#endif  // CROSSDESK_GUI_FEATURES_SETTINGS_AI_ASSISTANT_H_

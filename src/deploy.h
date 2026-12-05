// deploy.h - 部署流水线与模型清单
#pragma once

#include "common.h"
#include "ollama.h"

struct ModelSpec {
    std::wstring name;
    std::wstring desc;
    int ram;
    std::wstring note;
    std::wstring repo;
    std::wstring file;
    double sizeGb;
};

const std::vector<ModelSpec>& ModelSpecs();
const ModelSpec* SpecOf(const std::wstring& name);
std::wstring RecommendModel(double ramGb);
std::wstring SizeText(const ModelSpec& spec);

void DeployPipeline(const ModelSpec& spec, const LogFn& log, std::atomic<bool>& stop,
                    const ProgressFn& progress, bool useOfficial);

// --selftest
std::wstring SelftestJson();
void RunSelftest();

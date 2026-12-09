#pragma once
// The geoml API, exposed as operations. Each register function wraps one part of the API.

#include "model/Operation.h"

#include <string>
#include <vector>

namespace gui
{

void registerCurveOperations(OperationRegistry& registry);
void registerSurfaceOperations(OperationRegistry& registry);
void registerBlendOperations(OperationRegistry& registry);
void registerShapeOperations(OperationRegistry& registry);
void registerTransformOperations(OperationRegistry& registry);
void registerNamingOperations(OperationRegistry& registry);
void registerUtilityOperations(OperationRegistry& registry);
void registerParamOperations(OperationRegistry& registry);
void registerSdfOperations(OperationRegistry& registry);

inline void registerAllOperations(OperationRegistry& registry)
{
    registerParamOperations(registry);
    registerCurveOperations(registry);
    registerSurfaceOperations(registry);
    registerBlendOperations(registry);
    registerShapeOperations(registry);
    registerTransformOperations(registry);
    registerNamingOperations(registry);
    registerUtilityOperations(registry);
    registerSdfOperations(registry);
}

/// Registers an operation with id "category/name".
inline void addOperation(OperationRegistry& registry, std::string const& category, std::string const& name,
                         std::string const& signature, std::string const& doc, std::vector<ParamSpec> params,
                         std::function<OperationResult(Arguments const&)> run,
                         std::vector<std::string> consumes = {})
{
    OperationSpec spec;
    spec.id = category + "/" + name;
    spec.category = category;
    spec.name = name;
    spec.signature = signature;
    spec.doc = doc;
    spec.params = std::move(params);
    spec.run = std::move(run);
    spec.consumes = std::move(consumes);
    registry.add(std::move(spec));
}

inline std::string boolText(bool b)
{
    return b ? "true" : "false";
}

} // namespace gui

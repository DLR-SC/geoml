#pragma once
// Controller: ready-made example documents, built through the same operations the user has.

#include "render/RenderScene.h"

#include <QStringList>

#include <gp_Dir.hxx>

#include <optional>

namespace gui
{

class Document;

QStringList exampleNames();

/// Clears the document and builds example number index. Returns the id of the object to select.
int buildExample(Document& document, int index);

/// The direction to look from at example number index, if it has a preferred one.
std::optional<gp_Dir> exampleViewDirection(int index);

/// How to render example number index, if it is best seen in the render view.
std::optional<RenderSettings> exampleRenderSettings(int index);

} // namespace gui

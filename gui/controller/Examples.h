#pragma once
// Controller: ready-made example documents, built through the same operations the user has.

#include <QStringList>

namespace gui
{

class Document;

QStringList exampleNames();

/// Clears the document and builds example number index. Returns the id of the object to select.
int buildExample(Document& document, int index);

} // namespace gui

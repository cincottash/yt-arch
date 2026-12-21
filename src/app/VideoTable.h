// The list of a channel's videos: a ListTable (Explorer-style selection, hover tint, columns kept) that reports the
// hovered row for the thumbnail preview, and whose Space key chooses or leaves out the selected videos.
#pragma once

#include "ListTable.h"

class VideoTable : public ListTable {
    Q_OBJECT
public:
    using ListTable::ListTable;

signals:
    void toggleRequested();      // Space: choose or leave out the selected videos

protected:
    void keyPressEvent(QKeyEvent* e) override;
};

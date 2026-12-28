// ui_sort: the order of a list of songs, the same in both interfaces
#ifndef UI_SORT_H
#define UI_SORT_H
#include "ui_model.h"

// aOrder: places in aSrc in the order aSort (TUiSort) shows them. aOldestFirst: aSrc comes oldest first
// (the account's Liked music). Leaves when out of memory.
void UiSortOrderL(const RPointerArray<CUiItem>& aSrc, TInt aSort, TBool aOldestFirst, RArray<TInt>& aOrder);
#endif

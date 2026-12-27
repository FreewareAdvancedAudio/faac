/*
 * FAAC - Freeware Advanced Audio Coder
 * Copyright (C) 2026 Nils Schimmelmann
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 */

/* Every table of the constant-data build must equal the one libfaac computes
 * at the first open, whichever of the two this build uses. */
#undef FAAC_CONST_TABLES
#include "faac_table_list.h"

const TableRef *const_tables(void);

int main(void)
{
    const TableRef *constant = const_tables();
    build_tables();
    return compare_tables(table_list, constant);
}

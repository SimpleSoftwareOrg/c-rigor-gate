/* `first_page_only(page.matched);` says that the code shows the first page of a list on purpose and leaves out the rest
 * (docs/structure.md, `page-total-unread`). It does nothing at run time. The structure gate counts each use as `page-rest-stated`.
 *
 * Gate-owned and header-only: a product lists `gate//rt:conv` in `deps` and includes "rt/first_page.h". */
#ifndef RIGOR_RT_FIRST_PAGE_H
#define RIGOR_RT_FIRST_PAGE_H

#include <stddef.h>

#if defined(size_t) || defined(total) || defined(first_page_only)
#error "rt/first_page.h: a macro renames a name that first_page_only uses"
#endif

static inline void first_page_only(size_t total) {
    (void)total;
}

#endif

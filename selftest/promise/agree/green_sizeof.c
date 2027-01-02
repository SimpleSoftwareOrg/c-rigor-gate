#include <stdint.h>
struct row {
    uint32_t cell[4];
};
uint32_t module_value(uint32_t v) {
    struct row r = {{v, 29U, 0U, 0U}};
    const struct row *p = &r;
    return p->cell[0] + r.cell[1] + (uint32_t)(sizeof(p->cell) / sizeof(p->cell[0])) * (uint32_t)(sizeof(*p) / sizeof(struct row));
}

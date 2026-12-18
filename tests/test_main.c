#include <stdio.h>
#include <m6502.h>

#define CHECK(expression)                                                      \
    do {                                                                       \
        if (!(expression)) {                                                   \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression);  \
            return false;                                                      \
        }                                                                      \
    } while (0)

_Static_assert(sizeof(m6502_t) > 0, "m6502_t must be caller-allocatable");
_Static_assert(sizeof(m6502_bus_t) > 0, "m6502_bus_t must be defined");
_Static_assert(sizeof(m6502_config_t) > 0, "m6502_config_t must be defined");
_Static_assert(sizeof(m6502_registers_t) > 0, "m6502_registers_t must be defined");
_Static_assert(sizeof(m6502_cycle_info_t) > 0, "m6502_cycle_info_t must be defined");
_Static_assert(sizeof(m6502_step_result_t) > 0, "m6502_step_result_t must be defined");
_Static_assert(sizeof(m6502_opcode_info_t) > 0, "m6502_opcode_info_t must be defined");

static uint8_t test_read(void* context, uint16_t address, m6502_access_kind_t kind)
{
    (void)context;
    (void)address;
    (void)kind;
    return 0;
}

static void test_write(
    void* context,
    uint16_t address,
    uint8_t value,
    m6502_access_kind_t kind
)
{
    (void)context;
    (void)address;
    (void)value;
    (void)kind;
}

static bool test_initialization_and_getters(void)
{
    m6502_bus_t bus = {.read = test_read, .write = test_write};
    m6502_t first;
    m6502_t second;
    m6502_config_t config = {.unstable_magic = 0};
    m6502_registers_t registers;
    uint64_t cycles = UINT64_MAX;
    uint8_t status = 0;
    bool jammed = true;

    CHECK(m6502_init(&first, &bus, NULL) == M6502_OK);
    CHECK(m6502_init(&second, &bus, &config) == M6502_OK);

    CHECK(first.config.unstable_magic == M6502_DEFAULT_UNSTABLE_MAGIC);
    CHECK(second.config.unstable_magic == 0);
    CHECK(first.bus.read == test_read && first.bus.write == test_write && first.bus.peek == NULL);
    CHECK(first.regs.a == 0 && first.regs.x == 0 && first.regs.y == 0);
    CHECK(first.regs.sp == 0 && first.regs.pc == 0 && first.regs.p == UINT8_C(0x24));
    CHECK(first.addr == 0 && first.base == 0 && first.opcode == 0 && first.step == 0);
    CHECK(first.operand == 0 && first.data == 0 && first.initialized);
    CHECK(first.cycles == 0 && !first.jammed && first.rdy);
    CHECK(!first.reset_pending && !first.irq && !first.nmi && !first.nmi_pending && !first.so);
    CHECK(m6502_get_registers(&first, &registers) == M6502_OK);
    CHECK(registers.a == 0 && registers.x == 0 && registers.y == 0);
    CHECK(registers.sp == 0 && registers.pc == 0 && registers.p == UINT8_C(0x24));
    CHECK(m6502_get_status(&first, &status) == M6502_OK);
    CHECK(status == UINT8_C(0x24));
    CHECK(m6502_get_cycle_count(&first, &cycles) == M6502_OK && cycles == 0);
    CHECK(m6502_is_jammed(&first, &jammed) == M6502_OK && !jammed);

    first.regs.p = UINT8_C(0xD5);
    CHECK(m6502_get_registers(&first, &registers) == M6502_OK);
    CHECK(registers.p == UINT8_C(0xE5) && first.regs.p == UINT8_C(0xD5));
    CHECK(m6502_get_status(&first, &status) == M6502_OK && status == UINT8_C(0xE5));
    first.regs.p = UINT8_C(0x24);

    CHECK(m6502_set_irq_line(&first, true) == M6502_OK);
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(m6502_set_rdy_line(&first, false) == M6502_OK);
    CHECK(m6502_set_so_line(&first, true) == M6502_OK);
    CHECK(first.irq && first.nmi && first.nmi_pending && !first.rdy && first.so);
    CHECK(!second.irq && !second.nmi && !second.nmi_pending && second.rdy && !second.so);

    first.nmi_pending = false;
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(!first.nmi_pending);
    CHECK(m6502_set_nmi_line(&first, false) == M6502_OK);
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(first.nmi_pending);
    return true;
}

static bool test_invalid_initialization_and_outputs(void)
{
    m6502_bus_t bus = {.read = test_read, .write = test_write};
    m6502_bus_t missing_read = bus;
    m6502_bus_t missing_write = bus;
    m6502_t cpu;
    m6502_t empty = {0};
    m6502_registers_t registers = {.a = 1, .x = 2, .y = 3, .sp = 4, .pc = 5, .p = 6};
    uint8_t status = UINT8_C(0xA5);
    uint64_t cycles = UINT64_C(0x12345678);
    bool jammed = true;

    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.config.unstable_magic = UINT8_C(0x42);
    cpu.regs.a = UINT8_C(0x99);
    cpu.cycles = 7;
    missing_read.read = NULL;
    missing_write.write = NULL;

    CHECK(m6502_init(NULL, &bus, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_init(&cpu, NULL, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_init(&cpu, &missing_read, NULL) == M6502_ERROR_INVALID_BUS);
    CHECK(m6502_init(&cpu, &missing_write, NULL) == M6502_ERROR_INVALID_BUS);
    CHECK(cpu.initialized && cpu.config.unstable_magic == UINT8_C(0x42));
    CHECK(cpu.regs.a == UINT8_C(0x99) && cpu.cycles == 7);

    CHECK(m6502_get_registers(&empty, &registers) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(registers.a == 1 && registers.x == 2 && registers.y == 3);
    CHECK(registers.sp == 4 && registers.pc == 5 && registers.p == 6);
    CHECK(m6502_get_status(&empty, &status) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(status == UINT8_C(0xA5));
    CHECK(m6502_get_cycle_count(&empty, &cycles) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(cycles == UINT64_C(0x12345678));
    CHECK(m6502_is_jammed(&empty, &jammed) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(jammed);
    CHECK(m6502_set_irq_line(&empty, true) == M6502_ERROR_NOT_INITIALIZED);

    CHECK(m6502_get_status(&cpu, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_get_cycle_count(NULL, &cycles) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(cycles == UINT64_C(0x12345678));
    return true;
}

int main(void)
{
    return test_initialization_and_getters() && test_invalid_initialization_and_outputs() ? 0 : 1;
}

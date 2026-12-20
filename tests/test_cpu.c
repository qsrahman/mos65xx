#include <stdio.h>
#include <string.h>

#include <m6502.h>

#include "test_bus.h"

/*
 * A second transcription of the NMOS opcode matrix, in grid form (row = high nibble, column = low
 * nibble), checked against the table in src/opcodes.c.
 *
 * Token: flag, mnemonic, mode, minimum cycles, '*' if a page-crossing indexed read costs one more.
 * Flag: '!' undocumented, '~' undocumented and unstable. Modes: none = implied, A accumulator,
 * # immediate, z zp, zx zp,X, zy zp,Y, a abs, ax abs,X, ay abs,Y, r relative, i indirect,
 * xi (zp,X), iy (zp),Y. Undocumented SBC is the $EB alias.
 */
static const char* const matrix[16] = {
    "BRK7 ORAxi6 !KIL1 !SLOxi8 !NOPz3 ORAz3 ASLz5 !SLOz5 "
    "PHP3 ORA#2 ASLA2 !ANC#2 !NOPa4 ORAa4 ASLa6 !SLOa6",
    "BPLr2 ORAiy5* !KIL1 !SLOiy8 !NOPzx4 ORAzx4 ASLzx6 !SLOzx6 "
    "CLC2 ORAay4* !NOP2 !SLOay7 !NOPax4* ORAax4* ASLax7 !SLOax7",
    "JSRa6 ANDxi6 !KIL1 !RLAxi8 BITz3 ANDz3 ROLz5 !RLAz5 "
    "PLP4 AND#2 ROLA2 !ANC#2 BITa4 ANDa4 ROLa6 !RLAa6",
    "BMIr2 ANDiy5* !KIL1 !RLAiy8 !NOPzx4 ANDzx4 ROLzx6 !RLAzx6 "
    "SEC2 ANDay4* !NOP2 !RLAay7 !NOPax4* ANDax4* ROLax7 !RLAax7",
    "RTI6 EORxi6 !KIL1 !SRExi8 !NOPz3 EORz3 LSRz5 !SREz5 "
    "PHA3 EOR#2 LSRA2 !ALR#2 JMPa3 EORa4 LSRa6 !SREa6",
    "BVCr2 EORiy5* !KIL1 !SREiy8 !NOPzx4 EORzx4 LSRzx6 !SREzx6 "
    "CLI2 EORay4* !NOP2 !SREay7 !NOPax4* EORax4* LSRax7 !SREax7",
    "RTS6 ADCxi6 !KIL1 !RRAxi8 !NOPz3 ADCz3 RORz5 !RRAz5 "
    "PLA4 ADC#2 RORA2 !ARR#2 JMPi5 ADCa4 RORa6 !RRAa6",
    "BVSr2 ADCiy5* !KIL1 !RRAiy8 !NOPzx4 ADCzx4 RORzx6 !RRAzx6 "
    "SEI2 ADCay4* !NOP2 !RRAay7 !NOPax4* ADCax4* RORax7 !RRAax7",
    "!NOP#2 STAxi6 !NOP#2 !SAXxi6 STYz3 STAz3 STXz3 !SAXz3 "
    "DEY2 !NOP#2 TXA2 ~XAA#2 STYa4 STAa4 STXa4 !SAXa4",
    "BCCr2 STAiy6 !KIL1 ~AHXiy6 STYzx4 STAzx4 STXzy4 !SAXzy4 "
    "TYA2 STAay5 TXS2 ~TASay5 ~SHYax5 STAax5 ~SHXay5 ~AHXay5",
    "LDY#2 LDAxi6 LDX#2 !LAXxi6 LDYz3 LDAz3 LDXz3 !LAXz3 "
    "TAY2 LDA#2 TAX2 ~LXA#2 LDYa4 LDAa4 LDXa4 !LAXa4",
    "BCSr2 LDAiy5* !KIL1 !LAXiy5* LDYzx4 LDAzx4 LDXzy4 !LAXzy4 "
    "CLV2 LDAay4* TSX2 ~LASay4* LDYax4* LDAax4* LDXay4* !LAXay4*",
    "CPY#2 CMPxi6 !NOP#2 !DCPxi8 CPYz3 CMPz3 DECz5 !DCPz5 "
    "INY2 CMP#2 DEX2 !AXS#2 CPYa4 CMPa4 DECa6 !DCPa6",
    "BNEr2 CMPiy5* !KIL1 !DCPiy8 !NOPzx4 CMPzx4 DECzx6 !DCPzx6 "
    "CLD2 CMPay4* !NOP2 !DCPay7 !NOPax4* CMPax4* DECax7 !DCPax7",
    "CPX#2 SBCxi6 !NOP#2 !ISCxi8 CPXz3 SBCz3 INCz5 !ISCz5 "
    "INX2 SBC#2 NOP2 !SBC#2 CPXa4 SBCa4 INCa6 !ISCa6",
    "BEQr2 SBCiy5* !KIL1 !ISCiy8 !NOPzx4 SBCzx4 INCzx6 !ISCzx6 "
    "SED2 SBCay4* !NOP2 !ISCay7 !NOPax4* SBCax4* INCax7 !ISCax7",
};

/*
 * In m6502_operation_t order, four characters each, so an offset divided by 4 is the enum value.
 * "USB" stands for USBC.
 */
static const char mnemonics[] =
    "ADC AND ASL BCC BCS BEQ BIT BMI BNE BPL BRK BVC BVS CLC CLD CLI CLV CMP CPX CPY DEC DEX "
    "DEY EOR INC INX INY JMP JSR LDA LDX LDY LSR NOP ORA PHA PHP PLA PLP ROL ROR RTI RTS SBC "
    "SEC SED SEI STA STX STY TAX TAY TSX TXA TXS TYA SLO RLA SRE RRA SAX LAX DCP ISC ANC ALR "
    "ARR XAA AXS LXA USB LAS AHX TAS SHX SHY KIL ";

static const struct {
    const char* code;
    m6502_addressing_mode_t mode;
    int length;
} modes[] = {
    { "", M6502_ADDRESSING_IMPLIED, 1 },
    { "A", M6502_ADDRESSING_ACCUMULATOR, 1 },
    { "#", M6502_ADDRESSING_IMMEDIATE, 2 },
    { "z", M6502_ADDRESSING_ZERO_PAGE, 2 },
    { "zx", M6502_ADDRESSING_ZERO_PAGE_X, 2 },
    { "zy", M6502_ADDRESSING_ZERO_PAGE_Y, 2 },
    { "a", M6502_ADDRESSING_ABSOLUTE, 3 },
    { "ax", M6502_ADDRESSING_ABSOLUTE_X, 3 },
    { "ay", M6502_ADDRESSING_ABSOLUTE_Y, 3 },
    { "r", M6502_ADDRESSING_RELATIVE, 2 },
    { "i", M6502_ADDRESSING_INDIRECT, 3 },
    { "xi", M6502_ADDRESSING_INDEXED_INDIRECT, 2 },
    { "iy", M6502_ADDRESSING_INDIRECT_INDEXED, 2 },
};

/* Compare one table entry with its matrix token. */
static bool entry_matches(const m6502_opcode_info_t* info, const char* token) {
    const bool unstable = token[0] == '~';
    const bool undocumented = unstable || token[0] == '!';
    const char* text = token + (undocumented ? 1 : 0);
    char name[5] = { 0 };
    char code[3] = { 0 };
    const char* found;
    m6502_operation_t op;
    size_t code_length;
    size_t i;
    int cycles;
    int extra;

    memcpy(name, text, 3);
    name[3] = ' ';
    found = strstr(mnemonics, name);
    if (found == NULL) {
        return false;
    }
    op = (m6502_operation_t)((found - mnemonics) / 4);
    if (undocumented && op == M6502_OP_SBC) {
        op = M6502_OP_USBC;
    }

    text += 3;
    code_length = strcspn(text, "0123456789");
    if (code_length > 2) {
        return false;
    }
    memcpy(code, text, code_length);
    cycles = text[code_length] - '0';

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        if (strcmp(code, modes[i].code) == 0) {
            break;
        }
    }
    if (i == sizeof(modes) / sizeof(modes[0])) {
        return false;
    }
    /* A taken branch costs one more cycle, and a second one across a page. */
    extra = modes[i].mode == M6502_ADDRESSING_RELATIVE ? 2 : text[code_length + 1] == '*';

    return info->op == op && info->mode == modes[i].mode && info->length == modes[i].length &&
           info->min_cycles == cycles && info->max_cycles == cycles + extra &&
           info->undocumented == undocumented && info->unstable == unstable;
}

bool test_opcode_table(void) {
    int documented = 0;
    int undocumented = 0;
    int unstable = 0;
    int jam = 0;
    int unofficial_nop = 0;
    bool passed = true;
    int opcode = 0;

    for (int row = 0; row < 16; ++row) {
        const char* cursor = matrix[row];
        for (int column = 0; column < 16; ++column, ++opcode) {
            const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);
            char token[10] = { 0 };
            int used = 0;

            if (sscanf(cursor, "%9s%n", token, &used) != 1 || info->opcode != opcode ||
                !entry_matches(info, token)) {
                fprintf(stderr, "opcode table mismatch at $%02X (%s)\n", (unsigned)opcode, token);
                passed = false;
            }
            cursor += used;

            documented += !info->undocumented;
            undocumented += info->undocumented;
            unstable += info->unstable;
            jam += info->op == M6502_OP_KIL;
            unofficial_nop += info->op == M6502_OP_NOP && info->undocumented;
        }
    }

    if (documented != 151 || undocumented != 105 || unstable != 8 || jam != 12 ||
        unofficial_nop != 27) {
        fprintf(stderr,
                "opcode counts: %d documented, %d undocumented, %d unstable, %d JAM, %d NOP\n",
                documented, undocumented, unstable, jam, unofficial_nop);
        passed = false;
    }
    return passed;
}

/*
 * Every documented encoding run once from the same setup: code at $8000 with operand bytes $F0 $12,
 * A=$55, X=Y=$22, SP=$44, and $F0 wherever an addressing mode can reach, so that each operation
 * has one result whatever its mode. Every indexed address and every branch crosses a page.
 */
typedef enum { NONE, READ, WRITE, MODIFY, MASKED, SPECIAL } audit_class_t;

typedef struct {
    uint8_t opcode;
    m6502_operation_t op;
    m6502_addressing_mode_t mode;
    audit_class_t kind;
    uint8_t p_in;
    /* Expected afterwards; stored is the byte a write or modify leaves. */
    uint8_t a, x, y, sp, p;
    uint16_t pc;
    uint8_t stored;
} audit_t;

static const audit_t audit[] = {
    { 0x00, M6502_OP_BRK, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x20, 0x55, 0x22, 0x22, 0x41, 0x24,
      0x9000, 0x00 },
    { 0x01, M6502_OP_ORA, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0x03, M6502_OP_SLO, M6502_ADDRESSING_INDEXED_INDIRECT, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8002, 0xE0 },
    { 0x04, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x05, M6502_OP_ORA, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0xF5, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0x06, M6502_OP_ASL, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8002, 0xE0 },
    { 0x07, M6502_OP_SLO, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8002, 0xE0 },
    { 0x08, M6502_OP_PHP, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x43, 0x24,
      0x8001, 0x00 },
    { 0x09, M6502_OP_ORA, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0xF5, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0x0A, M6502_OP_ASL, M6502_ADDRESSING_ACCUMULATOR, NONE, 0x24, 0xAA, 0x22, 0x22, 0x44, 0xA4,
      0x8001, 0x00 },
    { 0x0B, M6502_OP_ANC, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x50, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x0C, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x0D, M6502_OP_ORA, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0xF5, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0x0E, M6502_OP_ASL, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8003, 0xE0 },
    { 0x0F, M6502_OP_SLO, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8003, 0xE0 },
    { 0x10, M6502_OP_BPL, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x7FF2, 0x00 },
    { 0x11, M6502_OP_ORA, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0x13, M6502_OP_SLO, M6502_ADDRESSING_INDIRECT_INDEXED, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8002, 0xE0 },
    { 0x14, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x15, M6502_OP_ORA, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0xF5, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0x16, M6502_OP_ASL, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8002, 0xE0 },
    { 0x17, M6502_OP_SLO, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8002, 0xE0 },
    { 0x18, M6502_OP_CLC, M6502_ADDRESSING_IMPLIED, NONE, 0xEF, 0x55, 0x22, 0x22, 0x44, 0xEE,
      0x8001, 0x00 },
    { 0x19, M6502_OP_ORA, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0xF5, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0x1A, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x1B, M6502_OP_SLO, M6502_ADDRESSING_ABSOLUTE_Y, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8003, 0xE0 },
    { 0x1C, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x1D, M6502_OP_ORA, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0xF5, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0x1E, M6502_OP_ASL, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8003, 0xE0 },
    { 0x1F, M6502_OP_SLO, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0xF5, 0x22, 0x22, 0x44,
      0xA5, 0x8003, 0xE0 },
    { 0x20, M6502_OP_JSR, M6502_ADDRESSING_ABSOLUTE, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x42, 0x24,
      0x12F0, 0x00 },
    { 0x21, M6502_OP_AND, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0x50, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x23, M6502_OP_RLA, M6502_ADDRESSING_INDEXED_INDIRECT, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8002, 0xE0 },
    { 0x24, M6502_OP_BIT, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0xE4,
      0x8002, 0x00 },
    { 0x25, M6502_OP_AND, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x50, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x26, M6502_OP_ROL, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8002, 0xE0 },
    { 0x27, M6502_OP_RLA, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8002, 0xE0 },
    { 0x28, M6502_OP_PLP, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x45, 0xE0,
      0x8001, 0x00 },
    { 0x29, M6502_OP_AND, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x50, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x2A, M6502_OP_ROL, M6502_ADDRESSING_ACCUMULATOR, NONE, 0x24, 0xAA, 0x22, 0x22, 0x44, 0xA4,
      0x8001, 0x00 },
    { 0x2B, M6502_OP_ANC, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x50, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x2C, M6502_OP_BIT, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0xE4,
      0x8003, 0x00 },
    { 0x2D, M6502_OP_AND, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x50, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x2E, M6502_OP_ROL, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8003, 0xE0 },
    { 0x2F, M6502_OP_RLA, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8003, 0xE0 },
    { 0x30, M6502_OP_BMI, M6502_ADDRESSING_RELATIVE, SPECIAL, 0xA4, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x7FF2, 0x00 },
    { 0x31, M6502_OP_AND, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0x50, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x33, M6502_OP_RLA, M6502_ADDRESSING_INDIRECT_INDEXED, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8002, 0xE0 },
    { 0x34, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x35, M6502_OP_AND, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x50, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x36, M6502_OP_ROL, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8002, 0xE0 },
    { 0x37, M6502_OP_RLA, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8002, 0xE0 },
    { 0x38, M6502_OP_SEC, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x25,
      0x8001, 0x00 },
    { 0x39, M6502_OP_AND, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0x50, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x3A, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x3B, M6502_OP_RLA, M6502_ADDRESSING_ABSOLUTE_Y, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8003, 0xE0 },
    { 0x3C, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x3D, M6502_OP_AND, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x50, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x3E, M6502_OP_ROL, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA5,
      0x8003, 0xE0 },
    { 0x3F, M6502_OP_RLA, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x40, 0x22, 0x22, 0x44,
      0x25, 0x8003, 0xE0 },
    { 0x40, M6502_OP_RTI, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x47, 0xE0,
      0x3412, 0x00 },
    { 0x41, M6502_OP_EOR, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0xA5, 0x22, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0x43, M6502_OP_SRE, M6502_ADDRESSING_INDEXED_INDIRECT, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x78 },
    { 0x44, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x45, M6502_OP_EOR, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0xA5, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0x46, M6502_OP_LSR, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x78 },
    { 0x47, M6502_OP_SRE, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x78 },
    { 0x48, M6502_OP_PHA, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x43, 0x24,
      0x8001, 0x00 },
    { 0x49, M6502_OP_EOR, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0xA5, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0x4A, M6502_OP_LSR, M6502_ADDRESSING_ACCUMULATOR, NONE, 0x24, 0x2A, 0x22, 0x22, 0x44, 0x25,
      0x8001, 0x00 },
    { 0x4B, M6502_OP_ALR, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x28, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x4C, M6502_OP_JMP, M6502_ADDRESSING_ABSOLUTE, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x12F0, 0x00 },
    { 0x4D, M6502_OP_EOR, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0xA5, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0x4E, M6502_OP_LSR, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x78 },
    { 0x4F, M6502_OP_SRE, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x78 },
    { 0x50, M6502_OP_BVC, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x7FF2, 0x00 },
    { 0x51, M6502_OP_EOR, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0xA5, 0x22, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0x53, M6502_OP_SRE, M6502_ADDRESSING_INDIRECT_INDEXED, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x78 },
    { 0x54, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x55, M6502_OP_EOR, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0xA5, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0x56, M6502_OP_LSR, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x78 },
    { 0x57, M6502_OP_SRE, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x78 },
    { 0x58, M6502_OP_CLI, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x20,
      0x8001, 0x00 },
    { 0x59, M6502_OP_EOR, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0xA5, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0x5A, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x5B, M6502_OP_SRE, M6502_ADDRESSING_ABSOLUTE_Y, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x78 },
    { 0x5C, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x5D, M6502_OP_EOR, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0xA5, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0x5E, M6502_OP_LSR, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x78 },
    { 0x5F, M6502_OP_SRE, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x2D, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x78 },
    { 0x60, M6502_OP_RTS, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x46, 0x24,
      0x12F1, 0x00 },
    { 0x61, M6502_OP_ADC, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0x45, 0x22, 0x22, 0x44,
      0x25, 0x8002, 0x00 },
    { 0x63, M6502_OP_RRA, M6502_ADDRESSING_INDEXED_INDIRECT, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8002, 0x78 },
    { 0x64, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x65, M6502_OP_ADC, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x45, 0x22, 0x22, 0x44, 0x25,
      0x8002, 0x00 },
    { 0x66, M6502_OP_ROR, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x78 },
    { 0x67, M6502_OP_RRA, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8002, 0x78 },
    { 0x68, M6502_OP_PLA, M6502_ADDRESSING_IMPLIED, SPECIAL, 0x24, 0xF0, 0x22, 0x22, 0x45, 0xA4,
      0x8001, 0x00 },
    { 0x69, M6502_OP_ADC, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x45, 0x22, 0x22, 0x44, 0x25,
      0x8002, 0x00 },
    { 0x6A, M6502_OP_ROR, M6502_ADDRESSING_ACCUMULATOR, NONE, 0x24, 0x2A, 0x22, 0x22, 0x44, 0x25,
      0x8001, 0x00 },
    { 0x6B, M6502_OP_ARR, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x28, 0x22, 0x22, 0x44,
      0x64, 0x8002, 0x00 },
    { 0x6C, M6502_OP_JMP, M6502_ADDRESSING_INDIRECT, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x90F0, 0x00 },
    { 0x6D, M6502_OP_ADC, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x45, 0x22, 0x22, 0x44, 0x25,
      0x8003, 0x00 },
    { 0x6E, M6502_OP_ROR, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x78 },
    { 0x6F, M6502_OP_RRA, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8003, 0x78 },
    { 0x70, M6502_OP_BVS, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x64, 0x55, 0x22, 0x22, 0x44, 0x64,
      0x7FF2, 0x00 },
    { 0x71, M6502_OP_ADC, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0x45, 0x22, 0x22, 0x44,
      0x25, 0x8002, 0x00 },
    { 0x73, M6502_OP_RRA, M6502_ADDRESSING_INDIRECT_INDEXED, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8002, 0x78 },
    { 0x74, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x75, M6502_OP_ADC, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x45, 0x22, 0x22, 0x44, 0x25,
      0x8002, 0x00 },
    { 0x76, M6502_OP_ROR, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x78 },
    { 0x77, M6502_OP_RRA, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8002, 0x78 },
    { 0x78, M6502_OP_SEI, M6502_ADDRESSING_IMPLIED, NONE, 0x20, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x79, M6502_OP_ADC, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0x45, 0x22, 0x22, 0x44, 0x25,
      0x8003, 0x00 },
    { 0x7A, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x7B, M6502_OP_RRA, M6502_ADDRESSING_ABSOLUTE_Y, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8003, 0x78 },
    { 0x7C, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0x7D, M6502_OP_ADC, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x45, 0x22, 0x22, 0x44, 0x25,
      0x8003, 0x00 },
    { 0x7E, M6502_OP_ROR, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x78 },
    { 0x7F, M6502_OP_RRA, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0xCD, 0x22, 0x22, 0x44,
      0xE4, 0x8003, 0x78 },
    { 0x80, M6502_OP_NOP, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x81, M6502_OP_STA, M6502_ADDRESSING_INDEXED_INDIRECT, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x55 },
    { 0x82, M6502_OP_NOP, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x83, M6502_OP_SAX, M6502_ADDRESSING_INDEXED_INDIRECT, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x84, M6502_OP_STY, M6502_ADDRESSING_ZERO_PAGE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x22 },
    { 0x85, M6502_OP_STA, M6502_ADDRESSING_ZERO_PAGE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x55 },
    { 0x86, M6502_OP_STX, M6502_ADDRESSING_ZERO_PAGE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x22 },
    { 0x87, M6502_OP_SAX, M6502_ADDRESSING_ZERO_PAGE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x88, M6502_OP_DEY, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x21, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x89, M6502_OP_NOP, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0x8A, M6502_OP_TXA, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x22, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x8B, M6502_OP_XAA, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x20, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x8C, M6502_OP_STY, M6502_ADDRESSING_ABSOLUTE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x22 },
    { 0x8D, M6502_OP_STA, M6502_ADDRESSING_ABSOLUTE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x55 },
    { 0x8E, M6502_OP_STX, M6502_ADDRESSING_ABSOLUTE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x22 },
    { 0x8F, M6502_OP_SAX, M6502_ADDRESSING_ABSOLUTE, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x00 },
    { 0x90, M6502_OP_BCC, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x7FF2, 0x00 },
    { 0x91, M6502_OP_STA, M6502_ADDRESSING_INDIRECT_INDEXED, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x55 },
    { 0x93, M6502_OP_AHX, M6502_ADDRESSING_INDIRECT_INDEXED, MASKED, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x94, M6502_OP_STY, M6502_ADDRESSING_ZERO_PAGE_X, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x22 },
    { 0x95, M6502_OP_STA, M6502_ADDRESSING_ZERO_PAGE_X, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x55 },
    { 0x96, M6502_OP_STX, M6502_ADDRESSING_ZERO_PAGE_Y, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x22 },
    { 0x97, M6502_OP_SAX, M6502_ADDRESSING_ZERO_PAGE_Y, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0x98, M6502_OP_TYA, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x22, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0x99, M6502_OP_STA, M6502_ADDRESSING_ABSOLUTE_Y, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x55 },
    { 0x9A, M6502_OP_TXS, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x22, 0x24,
      0x8001, 0x00 },
    { 0x9B, M6502_OP_TAS, M6502_ADDRESSING_ABSOLUTE_Y, MASKED, 0x24, 0x55, 0x22, 0x22, 0x00,
      0x24, 0x8003, 0x00 },
    { 0x9C, M6502_OP_SHY, M6502_ADDRESSING_ABSOLUTE_X, MASKED, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x02 },
    { 0x9D, M6502_OP_STA, M6502_ADDRESSING_ABSOLUTE_X, WRITE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x55 },
    { 0x9E, M6502_OP_SHX, M6502_ADDRESSING_ABSOLUTE_Y, MASKED, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x02 },
    { 0x9F, M6502_OP_AHX, M6502_ADDRESSING_ABSOLUTE_Y, MASKED, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0x00 },
    { 0xA0, M6502_OP_LDY, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0xF0, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xA1, M6502_OP_LDA, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0xF0, 0x22, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xA2, M6502_OP_LDX, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0xF0, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xA3, M6502_OP_LAX, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xA4, M6502_OP_LDY, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0xF0, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xA5, M6502_OP_LDA, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0xF0, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xA6, M6502_OP_LDX, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0xF0, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xA7, M6502_OP_LAX, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xA8, M6502_OP_TAY, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x55, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xA9, M6502_OP_LDA, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0xF0, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xAA, M6502_OP_TAX, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x55, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xAB, M6502_OP_LXA, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xAC, M6502_OP_LDY, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0x22, 0xF0, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xAD, M6502_OP_LDA, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0xF0, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xAE, M6502_OP_LDX, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0xF0, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xAF, M6502_OP_LAX, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8003, 0x00 },
    { 0xB0, M6502_OP_BCS, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x25, 0x55, 0x22, 0x22, 0x44, 0x25,
      0x7FF2, 0x00 },
    { 0xB1, M6502_OP_LDA, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0xF0, 0x22, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xB3, M6502_OP_LAX, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xB4, M6502_OP_LDY, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0xF0, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xB5, M6502_OP_LDA, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0xF0, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xB6, M6502_OP_LDX, M6502_ADDRESSING_ZERO_PAGE_Y, READ, 0x24, 0x55, 0xF0, 0x22, 0x44, 0xA4,
      0x8002, 0x00 },
    { 0xB7, M6502_OP_LAX, M6502_ADDRESSING_ZERO_PAGE_Y, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8002, 0x00 },
    { 0xB8, M6502_OP_CLV, M6502_ADDRESSING_IMPLIED, NONE, 0xEF, 0x55, 0x22, 0x22, 0x44, 0xAF,
      0x8001, 0x00 },
    { 0xB9, M6502_OP_LDA, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0xF0, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xBA, M6502_OP_TSX, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x44, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xBB, M6502_OP_LAS, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0x40, 0x40, 0x22, 0x40,
      0x24, 0x8003, 0x00 },
    { 0xBC, M6502_OP_LDY, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0xF0, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xBD, M6502_OP_LDA, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0xF0, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xBE, M6502_OP_LDX, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0x55, 0xF0, 0x22, 0x44, 0xA4,
      0x8003, 0x00 },
    { 0xBF, M6502_OP_LAX, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0xF0, 0xF0, 0x22, 0x44,
      0xA4, 0x8003, 0x00 },
    { 0xC0, M6502_OP_CPY, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xC1, M6502_OP_CMP, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0xC2, M6502_OP_NOP, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xC3, M6502_OP_DCP, M6502_ADDRESSING_INDEXED_INDIRECT, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xEF },
    { 0xC4, M6502_OP_CPY, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xC5, M6502_OP_CMP, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xC6, M6502_OP_DEC, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0xEF },
    { 0xC7, M6502_OP_DCP, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xEF },
    { 0xC8, M6502_OP_INY, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x23, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xC9, M6502_OP_CMP, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xCA, M6502_OP_DEX, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x21, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xCB, M6502_OP_AXS, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x10, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0xCC, M6502_OP_CPY, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xCD, M6502_OP_CMP, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xCE, M6502_OP_DEC, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0xEF },
    { 0xCF, M6502_OP_DCP, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0xEF },
    { 0xD0, M6502_OP_BNE, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x7FF2, 0x00 },
    { 0xD1, M6502_OP_CMP, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0xD3, M6502_OP_DCP, M6502_ADDRESSING_INDIRECT_INDEXED, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xEF },
    { 0xD4, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xD5, M6502_OP_CMP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xD6, M6502_OP_DEC, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0xEF },
    { 0xD7, M6502_OP_DCP, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xEF },
    { 0xD8, M6502_OP_CLD, M6502_ADDRESSING_IMPLIED, NONE, 0xEF, 0x55, 0x22, 0x22, 0x44, 0xE7,
      0x8001, 0x00 },
    { 0xD9, M6502_OP_CMP, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xDA, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xDB, M6502_OP_DCP, M6502_ADDRESSING_ABSOLUTE_Y, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0xEF },
    { 0xDC, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xDD, M6502_OP_CMP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xDE, M6502_OP_DEC, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0xEF },
    { 0xDF, M6502_OP_DCP, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0xEF },
    { 0xE0, M6502_OP_CPX, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xE1, M6502_OP_SBC, M6502_ADDRESSING_INDEXED_INDIRECT, READ, 0x24, 0x64, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0xE2, M6502_OP_NOP, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xE3, M6502_OP_ISC, M6502_ADDRESSING_INDEXED_INDIRECT, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xF1 },
    { 0xE4, M6502_OP_CPX, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xE5, M6502_OP_SBC, M6502_ADDRESSING_ZERO_PAGE, READ, 0x24, 0x64, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xE6, M6502_OP_INC, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0xF1 },
    { 0xE7, M6502_OP_ISC, M6502_ADDRESSING_ZERO_PAGE, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xF1 },
    { 0xE8, M6502_OP_INX, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x23, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xE9, M6502_OP_SBC, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x64, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xEA, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xEB, M6502_OP_USBC, M6502_ADDRESSING_IMMEDIATE, READ, 0x24, 0x64, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0xEC, M6502_OP_CPX, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xED, M6502_OP_SBC, M6502_ADDRESSING_ABSOLUTE, READ, 0x24, 0x64, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xEE, M6502_OP_INC, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0xF1 },
    { 0xEF, M6502_OP_ISC, M6502_ADDRESSING_ABSOLUTE, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0xF1 },
    { 0xF0, M6502_OP_BEQ, M6502_ADDRESSING_RELATIVE, SPECIAL, 0x26, 0x55, 0x22, 0x22, 0x44, 0x26,
      0x7FF2, 0x00 },
    { 0xF1, M6502_OP_SBC, M6502_ADDRESSING_INDIRECT_INDEXED, READ, 0x24, 0x64, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0x00 },
    { 0xF3, M6502_OP_ISC, M6502_ADDRESSING_INDIRECT_INDEXED, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xF1 },
    { 0xF4, M6502_OP_NOP, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xF5, M6502_OP_SBC, M6502_ADDRESSING_ZERO_PAGE_X, READ, 0x24, 0x64, 0x22, 0x22, 0x44, 0x24,
      0x8002, 0x00 },
    { 0xF6, M6502_OP_INC, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8002, 0xF1 },
    { 0xF7, M6502_OP_ISC, M6502_ADDRESSING_ZERO_PAGE_X, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8002, 0xF1 },
    { 0xF8, M6502_OP_SED, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x2C,
      0x8001, 0x00 },
    { 0xF9, M6502_OP_SBC, M6502_ADDRESSING_ABSOLUTE_Y, READ, 0x24, 0x64, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xFA, M6502_OP_NOP, M6502_ADDRESSING_IMPLIED, NONE, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8001, 0x00 },
    { 0xFB, M6502_OP_ISC, M6502_ADDRESSING_ABSOLUTE_Y, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0xF1 },
    { 0xFC, M6502_OP_NOP, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x55, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xFD, M6502_OP_SBC, M6502_ADDRESSING_ABSOLUTE_X, READ, 0x24, 0x64, 0x22, 0x22, 0x44, 0x24,
      0x8003, 0x00 },
    { 0xFE, M6502_OP_INC, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x55, 0x22, 0x22, 0x44, 0xA4,
      0x8003, 0xF1 },
    { 0xFF, M6502_OP_ISC, M6502_ADDRESSING_ABSOLUTE_X, MODIFY, 0x24, 0x63, 0x22, 0x22, 0x44,
      0x24, 0x8003, 0xF1 },
};

/* A bus cycle: the byte written, or -1 for a read. */
typedef struct {
    uint16_t addr;
    int data;
} cycle_t;

/* The cycles of a memory or two-cycle instruction, from the addressing mode and kind of access. */
static size_t addressed_cycles(const audit_t* row, cycle_t* out) {
    static const struct {
        m6502_addressing_mode_t mode;
        size_t count; /* reads before the effective address is used */
        uint16_t before[5];
        uint16_t effective;
    } addressing[] = {
        { M6502_ADDRESSING_ZERO_PAGE, 2, { 0x8000, 0x8001 }, 0x00F0 },
        { M6502_ADDRESSING_ZERO_PAGE_X, 3, { 0x8000, 0x8001, 0x00F0 }, 0x0012 },
        { M6502_ADDRESSING_ZERO_PAGE_Y, 3, { 0x8000, 0x8001, 0x00F0 }, 0x0012 },
        { M6502_ADDRESSING_ABSOLUTE, 3, { 0x8000, 0x8001, 0x8002 }, 0x12F0 },
        { M6502_ADDRESSING_ABSOLUTE_X, 4, { 0x8000, 0x8001, 0x8002, 0x1212 }, 0x1312 },
        { M6502_ADDRESSING_ABSOLUTE_Y, 4, { 0x8000, 0x8001, 0x8002, 0x1212 }, 0x1312 },
        { M6502_ADDRESSING_INDEXED_INDIRECT,
          5,
          { 0x8000, 0x8001, 0x00F0, 0x0012, 0x0013 },
          0x12F0 },
        { M6502_ADDRESSING_INDIRECT_INDEXED,
          5,
          { 0x8000, 0x8001, 0x00F0, 0x00F1, 0x1212 },
          0x1312 },
    };
    size_t n = 0;
    size_t i;
    size_t m;

    if (row->kind == NONE || row->mode == M6502_ADDRESSING_IMMEDIATE) {
        out[0] = (cycle_t){ 0x8000, -1 };
        out[1] = (cycle_t){ 0x8001, -1 };
        return 2;
    }
    for (m = 0; m < sizeof addressing / sizeof addressing[0] && addressing[m].mode != row->mode;
         ++m) {}
    if (m == sizeof addressing / sizeof addressing[0]) {
        return 0;
    }
    for (i = 0; i < addressing[m].count; ++i) {
        out[n++] = (cycle_t){ addressing[m].before[i], -1 };
    }
    if (row->kind == MASKED) {
        /* Every row here crosses a page, so the stored byte is also the address's high byte. */
        out[n++] = (cycle_t){ (uint16_t)((row->stored << 8) | (addressing[m].effective & 0x00FF)),
                              row->stored };
        return n;
    }
    out[n++] = (cycle_t){ addressing[m].effective, row->kind == WRITE ? row->stored : -1 };
    if (row->kind == MODIFY) {
        out[n++] = (cycle_t){ addressing[m].effective, 0xF0 };
        out[n++] = (cycle_t){ addressing[m].effective, row->stored };
    }
    return n;
}

/* The stack and control-flow instructions, cycle by cycle. */
static size_t special_cycles(const audit_t* row, cycle_t* out) {
    static const struct {
        uint8_t opcode;
        size_t count;
        cycle_t cycles[7];
    } traces[] = {
#define RD(a) { a, -1 }
        { 0x00,
          7,
          { RD(0x8000),
            RD(0x8001),
            { 0x0144, 0x80 },
            { 0x0143, 0x02 },
            { 0x0142, 0x30 },
            RD(0xFFFE),
            RD(0xFFFF) } },
        { 0x08, 3, { RD(0x8000), RD(0x8001), { 0x0144, 0x34 } } },
        { 0x20,
          6,
          { RD(0x8000), RD(0x8001), RD(0x0144), { 0x0144, 0x80 }, { 0x0143, 0x02 }, RD(0x8002) } },
        { 0x28, 4, { RD(0x8000), RD(0x8001), RD(0x0144), RD(0x0145) } },
        { 0x40, 6, { RD(0x8000), RD(0x8001), RD(0x0144), RD(0x0145), RD(0x0146), RD(0x0147) } },
        { 0x48, 3, { RD(0x8000), RD(0x8001), { 0x0144, 0x55 } } },
        { 0x4C, 3, { RD(0x8000), RD(0x8001), RD(0x8002) } },
        { 0x60, 6, { RD(0x8000), RD(0x8001), RD(0x0144), RD(0x0145), RD(0x0146), RD(0x12F0) } },
        { 0x68, 4, { RD(0x8000), RD(0x8001), RD(0x0144), RD(0x0145) } },
        { 0x6C, 5, { RD(0x8000), RD(0x8001), RD(0x8002), RD(0x12F0), RD(0x12F1) } },
    };
    static const cycle_t branch[] = { RD(0x8000), RD(0x8001), RD(0x8002), RD(0x80F2) };
#undef RD
    size_t i;

    if (row->mode == M6502_ADDRESSING_RELATIVE) {
        memcpy(out, branch, sizeof branch);
        return 4;
    }
    for (i = 0; i < sizeof traces / sizeof traces[0]; ++i) {
        if (traces[i].opcode == row->opcode) {
            memcpy(out, traces[i].cycles, traces[i].count * sizeof out[0]);
            return traces[i].count;
        }
    }
    return 0;
}

static bool check_encoding(const audit_t* row) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[8];
    const m6502_opcode_info_t* info = m6502_get_opcode_info(row->opcode);
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_step_result_t step;
    cycle_t want[8];
    const size_t count =
        row->kind == SPECIAL ? special_cycles(row, want) : addressed_cycles(row, want);
    size_t i;

    if (!m6502_test_bus_init(&spy, trace, 8)) {
        return false;
    }
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[0x8000] = row->opcode;
    spy.memory[0x8001] = 0xF0;
    spy.memory[0x8002] = 0x12;
    spy.memory[0x0012] = 0xF0; /* also the low byte of the (zp,X) pointer, $12F0 */
    spy.memory[0x0013] = 0x12;
    spy.memory[0x00F0] = 0xF0; /* also the low byte of the (zp),Y pointer, $12F0 */
    spy.memory[0x00F1] = 0x12;
    spy.memory[0x12F0] = 0xF0;
    spy.memory[0x12F1] = 0x90; /* JMP ($12F0) */
    spy.memory[0x1312] = 0xF0;
    spy.memory[0x0145] = 0xF0; /* pulled by PLA and PLP; RTS and RTI go on from here */
    spy.memory[0x0146] = 0x12;
    spy.memory[0x0147] = 0x34;
    spy.memory[0xFFFF] = 0x90;
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK) {
        return false;
    }
    cpu.regs = (m6502_registers_t){
        .a = 0x55, .x = 0x22, .y = 0x22, .sp = 0x44, .p = row->p_in, .pc = 0x8000
    };
    if (info->op != row->op || info->mode != row->mode || info->op == M6502_OP_KIL ||
        m6502_step_instruction(&cpu, &step) != M6502_OK ||
        step.outcome != M6502_STEP_INSTRUCTION_COMPLETE || step.cycles != count ||
        spy.trace_count != count || spy.overflow) {
        return false;
    }
    for (i = 0; i < count; ++i) {
        const bool write = want[i].data >= 0;

        if (trace[i].addr != want[i].addr || (trace[i].rw == M6502_BUS_WRITE) != write ||
            (write && trace[i].data != want[i].data) || trace[i].sync != (i == 0)) {
            return false;
        }
    }
    return cpu.regs.a == row->a && cpu.regs.x == row->x && cpu.regs.y == row->y &&
           cpu.regs.sp == row->sp && cpu.regs.p == row->p && cpu.regs.pc == row->pc;
}

/* Each encoding but the JAMs, which never complete, has a row, and each row passes. */
bool test_documented_opcodes(void) {
    bool seen[256] = { false };
    bool passed = true;
    size_t i;
    int opcode;

    for (i = 0; i < sizeof audit / sizeof audit[0]; ++i) {
        seen[audit[i].opcode] = true;
        if (!check_encoding(&audit[i])) {
            fprintf(stderr, "opcode $%02X fails its audit row\n",
                    (unsigned)audit[i].opcode);
            passed = false;
        }
    }
    for (opcode = 0; opcode < 256; ++opcode) {
        if (seen[opcode] == (m6502_get_opcode_info((uint8_t)opcode)->op == M6502_OP_KIL)) {
            fprintf(stderr, "opcode $%02X: audit and table disagree\n", (unsigned)opcode);
            passed = false;
        }
    }
    return passed;
}

/* Disassembles bytes placed at address and compares the text and the length. */
static bool disassembles(m6502_test_bus_t* spy, const m6502_t* cpu, uint16_t address,
                         const uint8_t* bytes, uint8_t length, const char* want) {
    char text[M6502_DISASSEMBLY_SIZE];
    uint8_t got = 0;
    uint8_t i;

    for (i = 0; i < length; ++i) {
        spy->memory[(uint16_t)(address + i)] = bytes[i];
    }
    if (m6502_disassemble(cpu, address, text, sizeof text, &got) != M6502_OK || got != length ||
        strcmp(text, want) != 0) {
        fprintf(stderr, "disassembly of $%02X: want \"%s\"\n", (unsigned)bytes[0], want);
        return false;
    }
    return true;
}

bool test_disassembly(void) {
    static const struct {
        uint16_t address;
        uint8_t bytes[3];
        uint8_t length;
        const char* text;
    } cases[] = {
        { 0x8000, { 0xEA }, 1, "NOP" },
        { 0x8000, { 0x0A }, 1, "ASL A" },
        { 0x8000, { 0xA9, 0x10 }, 2, "LDA #$10" },
        { 0x8000, { 0xA5, 0x10 }, 2, "LDA $10" },
        { 0x8000, { 0xB5, 0x10 }, 2, "LDA $10,X" },
        { 0x8000, { 0xB6, 0x10 }, 2, "LDX $10,Y" },
        { 0x8000, { 0xAD, 0x34, 0x12 }, 3, "LDA $1234" },
        { 0x8000, { 0xBD, 0x34, 0x12 }, 3, "LDA $1234,X" },
        { 0x8000, { 0xB9, 0x34, 0x12 }, 3, "LDA $1234,Y" },
        { 0x8000, { 0x6C, 0x34, 0x12 }, 3, "JMP ($1234)" },
        { 0x8000, { 0xA1, 0x10 }, 2, "LDA ($10,X)" },
        { 0x8000, { 0xB1, 0x10 }, 2, "LDA ($10),Y" },
        { 0x8000, { 0xD0, 0x02 }, 2, "BNE $8004" },
        { 0x8000, { 0xD0, 0xFE }, 2, "BNE $8000" },
        { 0xFFFF, { 0xAD, 0x34, 0x12 }, 3, "LDA $1234" }, /* operand wraps to $0000 */
        { 0x8000, { 0x07, 0x10 }, 2, "*SLO $10" },
        { 0x8000, { 0xEB, 0x10 }, 2, "*USBC #$10" },
        { 0x8000, { 0x1A }, 1, "*NOP" },
        { 0x8000, { 0x02 }, 1, "*KIL ; JAM" },
        { 0x8000, { 0x93, 0x10 }, 2, "*AHX ($10),Y ; unstable" },
    };
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[1];
    m6502_bus_t bus;
    m6502_t cpu;
    char text[M6502_DISASSEMBLY_SIZE] = "untouched";
    uint8_t length = 9;
    size_t i;
    int opcode;

    if (!m6502_test_bus_init(&spy, trace, 1)) {
        return false;
    }
    bus = m6502_test_bus_callbacks(&spy);
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK) {
        return false;
    }
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        if (!disassembles(&spy, &cpu, cases[i].address, cases[i].bytes, cases[i].length,
                          cases[i].text)) {
            return false;
        }
    }
    /* Every opcode fits the advertised buffer. */
    for (opcode = 0; opcode < 256; ++opcode) {
        spy.memory[0x8000] = (uint8_t)opcode;
        if (m6502_disassemble(&cpu, 0x8000, text, sizeof text, &length) != M6502_OK) {
            fprintf(stderr, "opcode $%02X does not disassemble\n", (unsigned)opcode);
            return false;
        }
    }

    spy.memory[0x8000] = 0xEA;
    length = 9;
    memcpy(text, "untouched", sizeof "untouched");
    if (m6502_disassemble(&cpu, 0x8000, text, 3, &length) != M6502_ERROR_BUFFER_TOO_SMALL ||
        m6502_disassemble(&cpu, 0x8000, NULL, sizeof text, &length) != M6502_ERROR_NULL_ARGUMENT ||
        m6502_disassemble(&cpu, 0x8000, text, sizeof text, NULL) != M6502_ERROR_NULL_ARGUMENT) {
        return false;
    }
    bus.peek = NULL;
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK ||
        m6502_disassemble(&cpu, 0x8000, text, sizeof text, &length) != M6502_ERROR_NO_PEEK) {
        return false;
    }
    /* No failure wrote anything, and nothing above used the read callback. */
    return strcmp(text, "untouched") == 0 && length == 9 && spy.cycles == 0;
}

bool test_trace_formatting(void) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t events[2];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_t before;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    m6502_trace_t record;
    char text[M6502_TRACE_SIZE] = "untouched";

    if (!m6502_test_bus_init(&spy, events, 2)) {
        return false;
    }
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[0x8000] = 0xA9;
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK) {
        return false;
    }
    cpu.regs = (m6502_registers_t){ .a = 1, .x = 2, .y = 3, .sp = 0xFD, .p = 0x24, .pc = 0x8000 };
    if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
        return false;
    }
    before = cpu;
    if (m6502_get_trace(&cpu, &cycle, &record) != M6502_OK ||
        m6502_format_trace(&record, text, 8) != M6502_ERROR_BUFFER_TOO_SMALL ||
        strcmp(text, "untouched") != 0 ||
        m6502_format_trace(&record, text, sizeof text) != M6502_OK ||
        strcmp(text, "1 R $8000 $A9 OPCODE  PC=8001 A=01 X=02 Y=03 SP=FD P=24 OP=A9 STEP=1 SYNC") !=
            0 ||
        memcmp(&before, &cpu, sizeof cpu) != 0 || spy.cycles != 1) {
        fprintf(stderr, "trace line: %s\n", text);
        return false;
    }
    /* The longest line still fits. */
    record.cycle.cycle = UINT64_MAX;
    record.cycle.access = M6502_ACCESS_OPERAND_FETCH;
    record.cycle.held = true;
    return m6502_format_trace(&record, text, sizeof text) == M6502_OK &&
           m6502_format_trace(NULL, text, sizeof text) == M6502_ERROR_NULL_ARGUMENT &&
           m6502_get_trace(&cpu, NULL, &record) == M6502_ERROR_NULL_ARGUMENT;
}

# MCP coding style

The MCP should be readable by any moderately experienced C programmer. These rules hold for the
MCP's own code. FatFS (`src/fatfs`) is an outside library and FELINC (`src/net/felinc`) is a copy
of a FELINC release: both keep their own style.

## Modules

- One module (a `.c` file with its `.h`) has one clear job. When a file does two jobs, split it.
- Every file starts with a module header: what the module is for, what it does *not* do (and
  where that lives instead), and anything a reader must know first (hardware, ownership).

```c
/**
 * @file memory.c
 *
 * The SDRAM allocator: hands out SDRAM in 4 KB pages and remembers who owns each block,
 * so a block can be freed when its program ends. Programs get system RAM below the top of
 * RAM without asking; only that top is kept here.
 */
```

## Function headers

Every function has a header with what it does and its inputs and outputs, in this form:

```c
/*
 * mem_sdram_alloc - take a block of SDRAM: the first free space that is large enough
 * Input:  size = bytes wanted (rounded up to whole pages); flags = 0 or MEM_CLEAR;
 *         owner = MEM_OWNER_xxx or a program level; name = short name (cut at 10 characters), or 0
 * Output: the address of the block, or 0 (no SDRAM, size 0, too little room, or the table is full)
 */
extern uint32_t mem_sdram_alloc(uint32_t size, uint16_t flags, uint8_t owner, const char * name);
```

- The first line: the function's name and what it does, in one line.
- `Input:` every parameter and what it means. `Input: none` when there are none.
- `Output:` the return value, the error values, and anything else the function changes
  (a global, a hardware register, memory it fills in). `Output: none` when there is nothing.
- Public functions (declared in the `.h`) have their header in the `.h`, because that is the
  interface other modules read. The definition in the `.c` gets no second copy, so the two can't
  drift apart.
- `static` functions have their header above the definition in the `.c`.

## Comments

- Comments explain **why**: a hardware quirk, a decision, a limit, history that still matters
  ("2.2.0: ..."). The code itself shows *how*; don't repeat it in words.
- No commented-out code. Git keeps the history.
- `TODO` only with what is missing and why it is not done yet.

## Layout

- 4 spaces per indent level, no tabs. Unix line endings (LF).
- Names: `module_action` for functions (`mem_sdram_alloc`, `fsys_open`), `UPPER_CASE` for macros
  and constants, `t_name` / `p_name` for types and pointer types (as the rest of the MCP).
- Machine-specific code goes behind `#if MODEL == ...` with the model named, never behind a test
  that is always true.

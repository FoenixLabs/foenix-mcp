BINFILE_START = 0x00000000;
FLASH_START = 0xFFC80000;   /* multi-boot: the MCP in flash block 1 (8 x 512 KB layout); the same layout as the A2560K */
VECTOR_START = 0x00000000;
STORE_START = 0x003A0000;
KERNEL_START = 0xFFC90000;

STACK_LEN = 0x400;
VECTOR_LEN = 0x1000;
STORE_LEN = 0x00040000;
KERNEL_LEN = 0x00070000;  /* the rest of the 512 KB block */
FLASH_LEN = 0x00080000;
PAGE_SIZE = 0x00010000;

MEMORY
{
  binpage0: org = BINFILE_START, len = VECTOR_LEN
  binpage1: org = BINFILE_START + VECTOR_LEN, len = PAGE_SIZE - VECTOR_LEN
  binpages: org = BINFILE_START + PAGE_SIZE, len = FLASH_LEN - PAGE_SIZE
  vectors : org = VECTOR_START, len = VECTOR_LEN
  lowram : org = VECTOR_START + VECTOR_LEN, len = PAGE_SIZE - VECTOR_LEN
  kernel: org = KERNEL_START, len = KERNEL_LEN
  storage: org = STORE_START, len = STORE_LEN
}

SECTIONS
{
  vectors : { *(VECTORS) } >vectors AT>binpage0
  data ALIGN(0x02) : { *(DATA) } >lowram AT>binpage1
  bss (NOLOAD) : { *(BSS) } >storage
  text ALIGN(0x02) : { *(CODE) } >kernel AT>binpages
  .dtors ALIGN(0x02) : { *(.dtors) } >kernel AT>binpages
  .ctors ALIGN(0x02) : { *(.ctors) } >kernel AT>binpages


  ___heap = ADDR(bss) + SIZEOF(bss);
  ___heapend = STORE_START + STORE_LEN - STACK_LEN;

  ___BSSSTART = ADDR(bss);
  ___BSSSIZE  = SIZEOF(bss);

  ___USER_STACK = 0x00010000;
  ___STACK = STORE_START + STORE_LEN;

  ___kernel_vma_start = ADDR(text);
  ___kernel_lma_start = LOADADDR(text);
  ___kernel_lma_end = ___kernel_lma_start + SIZEOF(text);

  ___memory_start = STORE_START;
}

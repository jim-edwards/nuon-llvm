/*
 * cctest: what a build with the VM Labs compiler computed, as
 * utils/nuon-cctest.py expect wrote it (mgcc -O2).
 */
#define HAVE_EXPECTED 1
static const u32 expect_feat[] = {
    0x171d8c9c, /* int32 */
    0x36b1b289, /* int8/16 */
    0x5c5b14af, /* int64 */
    0x23d7b576, /* divmod */
    0xfa0b4c78, /* shift */
    0xa104a5ab, /* compare */
    0x6cf291e3, /* convert */
    0xd18d0b74, /* bitops */
    0xfd1915ba, /* float */
    0x06f4b9bb, /* double */
    0xda85605e, /* fconv */
    0x9b530a71, /* libm */
    0xb411a1d6, /* struct */
    0x8878bff1, /* structarg */
    0x0cdcec72, /* union */
    0x84d94ff7, /* bitfield */
    0xb07e4768, /* array */
    0x8ab350c9, /* pointer */
    0x19d1c588, /* funcptr */
    0xa001eff1, /* string */
    0xd01ea841, /* switch */
    0x3844f470, /* loops */
    0xf24345e6, /* goto */
    0x299d58c5, /* recursion */
    0x651134b8, /* varargs */
    0x1cab42a6, /* manyargs */
    0x64262d00, /* setjmp */
    0x7bbbc17e, /* static */
    0x1899adab, /* volatile */
    0x7d610773, /* alloca */
    0x59758411, /* gnu-ext */
    0xdd8cddbc, /* libc */
    0x63b0f821, /* sprintf */
    0xb78f8995, /* qsort */
    0x58351244, /* ctype */
    0x3800f990, /* bigframe */
    0xe40b8927, /* c++class */
    0xb7a727b9, /* c++virt */
    0x4ee1b859, /* c++tmpl */
    0x07689d3d, /* c++except */
    0xf4b2f5b3, /* c++rtti */
    0x7f9e51c2, /* c++ctor */
};
static const u32 expect_bench[] = {
    0x7d60e491, /* dhry */
    0x7d9de145, /* sieve */
    0xfdb855c5, /* fib */
    0x0b0ce8e5, /* matmul */
    0x3d921c05, /* crc32 */
    0xe22de5c5, /* qsort */
    0xa09f0a85, /* sort */
    0xc2082205, /* list */
    0xa2290de5, /* strings */
    0xfeba9f25, /* memcpy */
    0x9895c685, /* fir */
    0x4171e9e5, /* float */
    0xa4afebc5, /* double */
    0xa36a84aa, /* int64 */
    0x2722b145, /* divide */
    0x9e111485, /* interp */
    0xb5b64685, /* hash */
    0xa5450b05, /* bits */
    0x6379ecc5, /* struct */
    0x5935b0c5, /* calls */
    0xf9b81105, /* c++virt */
    0x1b827665, /* c++tmpl */
};
#define EXPECT_FEAT(i) expect_feat[i]
#define EXPECT_BENCH(i) expect_bench[i]

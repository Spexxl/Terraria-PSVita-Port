/* Keep each branch-based Mono method table in range of its module's code. */
SECTIONS
{
  .aot_code : ALIGN(16)
  {
    */FNA.o(.text)
    */FNA.o(.data.rel.ro)
    */ReLogic.o(.text)
    */ReLogic.o(.data.rel.ro)
    */Terraria.o(.text)
    */Terraria.o(.data.rel.ro)
  }
}
INSERT BEFORE .text;

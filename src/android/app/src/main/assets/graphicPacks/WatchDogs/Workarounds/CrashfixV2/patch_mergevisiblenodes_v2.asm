[WatchDogs_USA_v0_MergeVisibleNodesFixV2]
moduleMatches = 0x7BC6F16F

# CRASH FIX V2.2 - MergeVisibleNodesGPUVisibilityLCDMA(JobScheduler2::CStreamSplitter&), funcao em 0x05B6DFAC.
# Entradas de 16 bytes {u16, u16 contagem, u32 INDICE DE BUCKET (+4), u32 (+8), u32 PONTEIRO DE OBJETO (+12)}. A funcao copia cada entrada
# valida para um registro de 24 bytes {-1, -1, ponteiro(+8), (+8 da entrada), contagem, ...} no bucket; outros jobs (ClusterRendererBuildBatches
# -> ProcessCluster, BeginBatch, DecrementActiveWorkLoad) leem esses registros e DEREFERENCIAM o ponteiro.
# Os logs mostram que o bloco de entrada contem LIXO (floats little-endian, cabecalho de heap): indice fora de 1..20 (v2.1) E, o que a v2.1 deixava
# passar, entradas com indice pequeno por acaso e ponteiro lixo (0xa31cd9f8, 0xaaa8a038, 0x57520fe0, 0x7f82f340, 0xceafb2c7...), que depois
# crashavam o consumidor. Todos os ponteiros lixo observados ficam FORA da MEM2 (0x10000000-0x4FFFFFFF).
# V2.2: em cada um dos 14 pontos que leem o indice (bla _caveN) o cave exige (1) indice em 1..20 e (2) ponteiro de objeto com nibble alto em 1..4
# (MEM2) ou 0xF (MEM1). Se falhar, abandona o RESTO DO BLOCO (LR = 0x05B6EC74, proximo bloco do laco externo). cr0 e LR estao mortos nesses
# pontos (o CTR tambem: so e usado em lacos curtos no inicio e no fim da funcao). No ponto 11 o ponteiro ja esta em r26 e o indice fica em CTR
# durante a checagem (o registrador base e o destino sao o mesmo r8). NAO ligue junto com o pack antigo "Crash fix MergeVisibleNodes" (ele anula este).

.origin = codecave

_cave1:
lwz r7, -12(r25)
cmplwi r7, 0
beq _bad1
cmplwi r7, 20
bgt _bad1
lwz r7, -4(r25)
rlwinm r7, r7, 4, 28, 31
cmplwi r7, 0
beq _bad1
cmplwi r7, 4
ble _good1
cmplwi r7, 15
beq _good1
_bad1:
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
blr
_good1:
lwz r7, -12(r25)
blr

_cave2:
lwz r0, 4(r25)
cmplwi r0, 0
beq _bad2
cmplwi r0, 20
bgt _bad2
lwz r0, 12(r25)
rlwinm r0, r0, 4, 28, 31
cmplwi r0, 0
beq _bad2
cmplwi r0, 4
ble _good2
cmplwi r0, 15
beq _good2
_bad2:
lis r0, 0x05B6
ori r0, r0, 0xEC74
mtlr r0
blr
_good2:
lwz r0, 4(r25)
blr

_cave3:
lwz r7, 4(r5)
cmplwi r7, 0
beq _bad3
cmplwi r7, 20
bgt _bad3
lwz r7, 12(r5)
rlwinm r7, r7, 4, 28, 31
cmplwi r7, 0
beq _bad3
cmplwi r7, 4
ble _good3
cmplwi r7, 15
beq _good3
_bad3:
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
blr
_good3:
lwz r7, 4(r5)
blr

_cave4:
lwz r10, -12(r23)
cmplwi r10, 0
beq _bad4
cmplwi r10, 20
bgt _bad4
lwz r10, -4(r23)
rlwinm r10, r10, 4, 28, 31
cmplwi r10, 0
beq _bad4
cmplwi r10, 4
ble _good4
cmplwi r10, 15
beq _good4
_bad4:
lis r10, 0x05B6
ori r10, r10, 0xEC74
mtlr r10
blr
_good4:
lwz r10, -12(r23)
blr

_cave5:
lwz r4, 4(r23)
cmplwi r4, 0
beq _bad5
cmplwi r4, 20
bgt _bad5
lwz r4, 12(r23)
rlwinm r4, r4, 4, 28, 31
cmplwi r4, 0
beq _bad5
cmplwi r4, 4
ble _good5
cmplwi r4, 15
beq _good5
_bad5:
lis r4, 0x05B6
ori r4, r4, 0xEC74
mtlr r4
blr
_good5:
lwz r4, 4(r23)
blr

_cave6:
lwz r0, 4(r4)
cmplwi r0, 0
beq _bad6
cmplwi r0, 20
bgt _bad6
lwz r0, 12(r4)
rlwinm r0, r0, 4, 28, 31
cmplwi r0, 0
beq _bad6
cmplwi r0, 4
ble _good6
cmplwi r0, 15
beq _good6
_bad6:
lis r0, 0x05B6
ori r0, r0, 0xEC74
mtlr r0
blr
_good6:
lwz r0, 4(r4)
blr

_cave7:
lwz r6, -12(r27)
cmplwi r6, 0
beq _bad7
cmplwi r6, 20
bgt _bad7
lwz r6, -4(r27)
rlwinm r6, r6, 4, 28, 31
cmplwi r6, 0
beq _bad7
cmplwi r6, 4
ble _good7
cmplwi r6, 15
beq _good7
_bad7:
lis r6, 0x05B6
ori r6, r6, 0xEC74
mtlr r6
blr
_good7:
lwz r6, -12(r27)
blr

_cave8:
lwz r7, 4(r27)
cmplwi r7, 0
beq _bad8
cmplwi r7, 20
bgt _bad8
lwz r7, 12(r27)
rlwinm r7, r7, 4, 28, 31
cmplwi r7, 0
beq _bad8
cmplwi r7, 4
ble _good8
cmplwi r7, 15
beq _good8
_bad8:
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
blr
_good8:
lwz r7, 4(r27)
blr

_cave9:
lwz r4, -12(r27)
cmplwi r4, 0
beq _bad9
cmplwi r4, 20
bgt _bad9
lwz r4, -4(r27)
rlwinm r4, r4, 4, 28, 31
cmplwi r4, 0
beq _bad9
cmplwi r4, 4
ble _good9
cmplwi r4, 15
beq _good9
_bad9:
lis r4, 0x05B6
ori r4, r4, 0xEC74
mtlr r4
blr
_good9:
lwz r4, -12(r27)
blr

_cave10:
lwz r4, 4(r27)
cmplwi r4, 0
beq _bad10
cmplwi r4, 20
bgt _bad10
lwz r4, 12(r27)
rlwinm r4, r4, 4, 28, 31
cmplwi r4, 0
beq _bad10
cmplwi r4, 4
ble _good10
cmplwi r4, 15
beq _good10
_bad10:
lis r4, 0x05B6
ori r4, r4, 0xEC74
mtlr r4
blr
_good10:
lwz r4, 4(r27)
blr

_cave11:
lwz r8, 4(r8)
mtctr r8
cmplwi r8, 0
beq _bad11
cmplwi r8, 20
bgt _bad11
rlwinm r8, r26, 4, 28, 31
cmplwi r8, 0
beq _bad11
cmplwi r8, 4
ble _good11
cmplwi r8, 15
beq _good11
_bad11:
lis r8, 0x05B6
ori r8, r8, 0xEC74
mtlr r8
blr
_good11:
mfctr r8
blr

_cave12:
lwz r5, -12(r28)
cmplwi r5, 0
beq _bad12
cmplwi r5, 20
bgt _bad12
lwz r5, -4(r28)
rlwinm r5, r5, 4, 28, 31
cmplwi r5, 0
beq _bad12
cmplwi r5, 4
ble _good12
cmplwi r5, 15
beq _good12
_bad12:
lis r5, 0x05B6
ori r5, r5, 0xEC74
mtlr r5
blr
_good12:
lwz r5, -12(r28)
blr

_cave13:
lwz r8, 4(r28)
cmplwi r8, 0
beq _bad13
cmplwi r8, 20
bgt _bad13
lwz r8, 12(r28)
rlwinm r8, r8, 4, 28, 31
cmplwi r8, 0
beq _bad13
cmplwi r8, 4
ble _good13
cmplwi r8, 15
beq _good13
_bad13:
lis r8, 0x05B6
ori r8, r8, 0xEC74
mtlr r8
blr
_good13:
lwz r8, 4(r28)
blr

_cave14:
lwz r0, 4(r11)
cmplwi r0, 0
beq _bad14
cmplwi r0, 20
bgt _bad14
lwz r0, 12(r11)
rlwinm r0, r0, 4, 28, 31
cmplwi r0, 0
beq _bad14
cmplwi r0, 4
ble _good14
cmplwi r0, 15
beq _good14
_bad14:
lis r0, 0x05B6
ori r0, r0, 0xEC74
mtlr r0
blr
_good14:
lwz r0, 4(r11)
blr

0x05B6E234 = bla _cave1
0x05B6E2D0 = bla _cave2
0x05B6E388 = bla _cave3
0x05B6E458 = bla _cave4
0x05B6E4F8 = bla _cave5
0x05B6E5B8 = bla _cave6
0x05B6E69C = bla _cave7
0x05B6E73C = bla _cave8
0x05B6E84C = bla _cave9
0x05B6E8EC = bla _cave10
0x05B6E9B4 = bla _cave11
0x05B6EA88 = bla _cave12
0x05B6EB28 = bla _cave13
0x05B6EBE4 = bla _cave14

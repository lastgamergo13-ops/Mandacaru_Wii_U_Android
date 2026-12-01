[WatchDogs_USA_v0_MergeVisibleNodesFixV2]
moduleMatches = 0x7BC6F16F

# CRASH FIX V2.1 - MergeVisibleNodesGPUVisibilityLCDMA(JobScheduler2::CStreamSplitter&), funcao em 0x05B6DFAC.
# Entradas de 16 bytes {u16, u16 contagem, u32 INDICE DE BUCKET, u32, u32}. Os buckets sao um array de pilha de 21 elementos de 24 bytes
# (ver "li r4,21 / li r5,24"), mas SO OS INDICES 1..20 SAO INICIALIZADOS (o elemento 0 fica zerado: base nula). O jogo base v0 le o indice
# sem checar: (a) indice >= 21 acessa memoria fora do array (log da secao 5: 0x24b6ddb6); (b) indice 0 usa o bucket 0 com ponteiro base NULO e
# faz "stw r21,12(r10)" no endereco 0x0000000C (crash do log v2 de 21:09). Os dois logs v2 mostram que o bloco de entrada contem LIXO (floats em
# little-endian e cabecalho de bloco de heap), isto e, o jogo esta lendo um array que nao e o dele.
# V2.1: em cada um dos 14 pontos que leem o indice, o lwz vira "bla _caveN". O cave refaz o lwz; se o indice NAO estiver em 1..20 troca o LR
# para 0x05B6EC74 (fim do bloco atual: proximo bloco do laco externo, que ja era o destino de saida da funcao) e retorna direto la, descartando
# o RESTO DO BLOCO (um bloco valido nao tem indice invalido; um bloco com lixo e abandonado em vez de gerar registros lixo para quem consome
# depois, como no crash em CFrameDynamicVertexBuffer::BeginBatch do log v2 de 21:13). Os registros ja gravados nos buckets continuam validos.
# cr0 e LR estao mortos nesses pontos. NAO ligue junto com o pack antigo "Crash fix MergeVisibleNodes" (ele anula este).

.origin = codecave

_cave1:
lwz r7, -12(r25)
cmplwi r7, 0
beq _bad1
cmplwi r7, 20
ble _ok1
_bad1:
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
_ok1:
blr

_cave2:
lwz r0, 4(r25)
cmplwi r0, 0
beq _bad2
cmplwi r0, 20
ble _ok2
_bad2:
lis r0, 0x05B6
ori r0, r0, 0xEC74
mtlr r0
_ok2:
blr

_cave3:
lwz r7, 4(r5)
cmplwi r7, 0
beq _bad3
cmplwi r7, 20
ble _ok3
_bad3:
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
_ok3:
blr

_cave4:
lwz r10, -12(r23)
cmplwi r10, 0
beq _bad4
cmplwi r10, 20
ble _ok4
_bad4:
lis r10, 0x05B6
ori r10, r10, 0xEC74
mtlr r10
_ok4:
blr

_cave5:
lwz r4, 4(r23)
cmplwi r4, 0
beq _bad5
cmplwi r4, 20
ble _ok5
_bad5:
lis r4, 0x05B6
ori r4, r4, 0xEC74
mtlr r4
_ok5:
blr

_cave6:
lwz r0, 4(r4)
cmplwi r0, 0
beq _bad6
cmplwi r0, 20
ble _ok6
_bad6:
lis r0, 0x05B6
ori r0, r0, 0xEC74
mtlr r0
_ok6:
blr

_cave7:
lwz r6, -12(r27)
cmplwi r6, 0
beq _bad7
cmplwi r6, 20
ble _ok7
_bad7:
lis r6, 0x05B6
ori r6, r6, 0xEC74
mtlr r6
_ok7:
blr

_cave8:
lwz r7, 4(r27)
cmplwi r7, 0
beq _bad8
cmplwi r7, 20
ble _ok8
_bad8:
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
_ok8:
blr

_cave9:
lwz r4, -12(r27)
cmplwi r4, 0
beq _bad9
cmplwi r4, 20
ble _ok9
_bad9:
lis r4, 0x05B6
ori r4, r4, 0xEC74
mtlr r4
_ok9:
blr

_cave10:
lwz r4, 4(r27)
cmplwi r4, 0
beq _bad10
cmplwi r4, 20
ble _ok10
_bad10:
lis r4, 0x05B6
ori r4, r4, 0xEC74
mtlr r4
_ok10:
blr

_cave11:
lwz r8, 4(r8)
cmplwi r8, 0
beq _bad11
cmplwi r8, 20
ble _ok11
_bad11:
lis r8, 0x05B6
ori r8, r8, 0xEC74
mtlr r8
_ok11:
blr

_cave12:
lwz r5, -12(r28)
cmplwi r5, 0
beq _bad12
cmplwi r5, 20
ble _ok12
_bad12:
lis r5, 0x05B6
ori r5, r5, 0xEC74
mtlr r5
_ok12:
blr

_cave13:
lwz r8, 4(r28)
cmplwi r8, 0
beq _bad13
cmplwi r8, 20
ble _ok13
_bad13:
lis r8, 0x05B6
ori r8, r8, 0xEC74
mtlr r8
_ok13:
blr

_cave14:
lwz r0, 4(r11)
cmplwi r0, 0
beq _bad14
cmplwi r0, 20
ble _ok14
_bad14:
lis r0, 0x05B6
ori r0, r0, 0xEC74
mtlr r0
_ok14:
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

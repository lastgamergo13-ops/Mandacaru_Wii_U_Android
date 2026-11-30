[WatchDogs_USA_v0_MergeVisibleNodesFixV2]
moduleMatches = 0x7BC6F16F

# CRASH FIX V2 - MergeVisibleNodesGPUVisibilityLCDMA(JobScheduler2::CStreamSplitter&), funcao em 0x05B6DFAC.
# O jogo (base v0, sem atualizacao) le do Locked Cache uma entrada de 16 bytes {u16, u16 contagem, u32 INDICE DE BUCKET, u32, u32} e usa
# o indice SEM checar o limite: os buckets sao um array de pilha com EXATAMENTE 21 elementos de 24 bytes (construido com "li r4,21 / li r5,24"
# e percorrido com "cmpwi r22,21"). Nas entradas lixo (ex.: 0x24b6ddb6) mulli r,r,24 / add / lwz 16(r) acessa memoria invalida e crasha.
# O contorno antigo (Crash fix MergeVisibleNodes) fazia a funcao retornar na hora, o que deixa a cena 3D SEM objetos (sem personagem/mundo).
# Aqui a funcao continua rodando e so IGNORA a entrada quando indice >= 21 (como se a contagem fosse 0).
# Cada ponto que le o indice (14 no trecho disponivel do dump) vira "bla _caveN": o cave refaz o lwz original, compara com 21 e, se invalido,
# troca o LR para o endereco "proxima entrada" (o mesmo destino do beq de contagem zero) e retorna direto la.
# NAO ligue junto com o pack antigo "Crash fix MergeVisibleNodes" (ele sobrescreve o inicio da funcao e anula este).

.origin = codecave

_cave1:
lwz r7, -12(r25)
cmplwi r7, 21
blt _ok1
lis r7, 0x05B6
ori r7, r7, 0xE2C4
mtlr r7
_ok1:
blr

_cave2:
lwz r0, 4(r25)
cmplwi r0, 21
blt _ok2
lis r0, 0x05B6
ori r0, r0, 0xE360
mtlr r0
_ok2:
blr

_cave3:
lwz r7, 4(r5)
cmplwi r7, 21
blt _ok3
lis r7, 0x05B6
ori r7, r7, 0xEC74
mtlr r7
_ok3:
blr

_cave4:
lwz r10, -12(r23)
cmplwi r10, 21
blt _ok4
lis r10, 0x05B6
ori r10, r10, 0xE4EC
mtlr r10
_ok4:
blr

_cave5:
lwz r4, 4(r23)
cmplwi r4, 21
blt _ok5
lis r4, 0x05B6
ori r4, r4, 0xE58C
mtlr r4
_ok5:
blr

_cave6:
lwz r0, 4(r4)
cmplwi r0, 21
blt _ok6
lis r0, 0x05B6
ori r0, r0, 0xE648
mtlr r0
_ok6:
blr

_cave7:
lwz r6, -12(r27)
cmplwi r6, 21
blt _ok7
lis r6, 0x05B6
ori r6, r6, 0xE730
mtlr r6
_ok7:
blr

_cave8:
lwz r7, 4(r27)
cmplwi r7, 21
blt _ok8
lis r7, 0x05B6
ori r7, r7, 0xE7D0
mtlr r7
_ok8:
blr

_cave9:
lwz r4, -12(r27)
cmplwi r4, 21
blt _ok9
lis r4, 0x05B6
ori r4, r4, 0xE8E0
mtlr r4
_ok9:
blr

_cave10:
lwz r4, 4(r27)
cmplwi r4, 21
blt _ok10
lis r4, 0x05B6
ori r4, r4, 0xE980
mtlr r4
_ok10:
blr

_cave11:
lwz r8, 4(r8)
cmplwi r8, 21
blt _ok11
lis r8, 0x05B6
ori r8, r8, 0xEA40
mtlr r8
_ok11:
blr

_cave12:
lwz r5, -12(r28)
cmplwi r5, 21
blt _ok12
lis r5, 0x05B6
ori r5, r5, 0xEB1C
mtlr r5
_ok12:
blr

_cave13:
lwz r8, 4(r28)
cmplwi r8, 21
blt _ok13
lis r8, 0x05B6
ori r8, r8, 0xEBB8
mtlr r8
_ok13:
blr

_cave14:
lwz r0, 4(r11)
cmplwi r0, 21
blt _ok14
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

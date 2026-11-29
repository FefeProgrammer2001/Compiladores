# Analisador de Expressões Aritméticas

Programa em C que lê expressões aritméticas digitadas pelo usuário e passa cada uma pelas etapas clássicas de um compilador em miniatura:

```
texto ──► Léxico ──► Sintático ──► Infixa→Pós-fixa ──► Árvore (AST) ──► Avaliação
          tokens     validação     (Shunting-yard)      sintática         resultado
```

Operações suportadas: `+`, `-`, `*`, `/`, `+`/`-` unários e parênteses, com números inteiros ou decimais (`3`, `4.25`).

---

## Compilação e execução

O projeto usa um `Makefile`:

| Comando      | Resultado                                       |
|--------------|-------------------------------------------------|
| `make` / `make bin` | gera o executável `analisador` (`analisador.exe` no Windows) |
| `make obj`   | gera apenas o objeto `analisador.o` (`-c`)      |
| `make asm`   | gera o assembly `analisador.s` (`-S`)           |
| `make run`   | compila (se necessário) e executa               |
| `make clean` | remove `.o`, `.s` e o executável                |

Sem o Makefile:

```
gcc -std=c99 -Wall analisador.c -o analisador -lm
```

Digite uma expressão por linha; `sair` (ou fim de entrada / Ctrl+Z no Windows) encerra.

### Exemplo de execução

```
Expressão: -(3 + 4) * 2 / 0.5
Tokens:   <MENOS, -> <ABRE_PAREN, (> <NUMERO, 3> <MAIS, +> <NUMERO, 4> <FECHA_PAREN, )> <VEZES, *> <NUMERO, 2> <DIVIDIR, /> <NUMERO, 0.5>
Pós-fixa: 3 4 + neg 2 * 0.5 /
Árvore sintática abstrata:
/
├── *
│   ├── neg
│   │   └── +
│   │       ├── 3
│   │       └── 4
│   └── 2
└── 0.5
Resultado: -28
```

---

## 1. Análise léxica (`analisador_lexico`)

Percorre a string caractere a caractere e agrupa os caracteres em **tokens**. Cada token guarda o tipo, a coluna onde começa e um valor:

```c
typedef struct {
    TipoToken tipo;
    int coluna;
    union {
        double numero;   /* usado quando tipo == NUMERO      */
        char simbolo;    /* usado nos operadores/parênteses  */
    } valor;
} Token;
```

A `union` economiza memória: um token nunca é número e símbolo ao mesmo tempo, então os dois campos compartilham o mesmo espaço, e o campo `tipo` indica qual deles é válido.

### Tokens reconhecidos

| Lexema | Token | Padrão |
|---|---|---|
| `+` | `MAIS` | `\+` |
| `-` | `MENOS` | `-` |
| `*` | `VEZES` | `\*` |
| `/` | `DIVIDIR` | `/` |
| `(` | `ABRE_PAREN` | `\(` |
| `)` | `FECHA_PAREN` | `\)` |
| `12`, `3.5` | `NUMERO` | `[0-9]+(\.[0-9]+)?` |

Espaços em branco são descartados.

### Como os números são lidos

O léxico usa a regra do **maior lexema possível** (*maximal munch*): ao encontrar um dígito ou um ponto, consome todos os caracteres seguintes que sejam dígitos ou `.` e só depois verifica se o lexema é válido:

- não pode começar nem terminar com `.` (`.5` e `5.` são rejeitados);
- no máximo um `.` (`4.5.1` é rejeitado).

Assim, `4.5.1` gera **um único** erro `número mal formado '4.5.1'`, e não vários erros picados.

### Erros léxicos

- `caractere inválido` — qualquer símbolo fora do alfabeto (`$`, `x`, `ç`...).
- `número mal formado` — lexema numérico que viola as regras acima.

O léxico **não para no primeiro erro**: ele registra todos e continua, para que o usuário veja todos os problemas de uma vez. A coluna é contada em caracteres UTF-8 (um `ç` conta como uma coluna), de modo que o `^` aponta para o lugar certo.

> **Unário x binário:** o léxico não sabe se um `-` é subtração ou negação — isso depende do contexto, e contexto é trabalho do sintático. Por isso todo `-` sai do léxico como `MENOS`.

---

## 2. Análise sintática (`analisador_sintatico`)

Verifica se a sequência de tokens forma uma expressão bem construída. A gramática da linguagem, já com precedência e associatividade embutidas, é:

```
E → E + T | E - T | T          (soma/subtração: menor precedência)
T → T * F | T / F | F          (multiplicação/divisão)
F → + F | - F | ( E ) | num    (unários, parênteses e números: maior precedência)
```

### Como a validação funciona

Em vez de implementar a gramática com uma função por regra, a validação usa um **autômato com uma pilha**:

**a) Um estado: `espera_operando`.** Uma expressão aritmética sempre alterna entre *operando* e *operador*. O analisador guarda qual dos dois está esperando:

| Esperando | Token aceito | Vai para |
|---|---|---|
| operando | `NUMERO` | operador |
| operando | `(` | operando |
| operando | `+` / `-` → viram **unários** | operando |
| operador | `+ - * /` (binários) | operando |
| operador | `)` | operador |

Qualquer combinação fora da tabela é erro: `1 2` (operador esperado), `2 * * 3` (operando esperado entre `*` e `*`), `* 3` (expressão não pode começar com `*`), `3 +` no final (expressão incompleta).

**É aqui que `+`/`-` unários são identificados:** se um `+` ou `-` aparece quando se espera um operando (início da expressão, depois de `(` ou depois de outro operador), ele é reclassificado como `MAIS_UNARIO` / `MENOS_UNARIO`.

**b) Uma pilha para os parênteses.** Cada `(` empilha sua coluna; cada `)` desempilha.
- `)` com a pilha vazia → `')' sem '(' correspondente`;
- pilha não vazia no fim → `'(' sem ')' correspondente` (apontando a coluna do `(` que ficou aberto);
- `()` → `parênteses vazios`.

A pilha é necessária porque o balanceamento de parênteses não pode ser verificado só com um número finito de estados (é uma linguagem livre de contexto, não regular). Um autômato finito com uma pilha é, por definição, um **autômato de pilha**, o reconhecedor de linguagens livres de contexto.

Assim como o léxico, o sintático acumula todos os erros e os ordena pela coluna antes de exibir.

---

## 3. Conversão para pós-fixa (`infixa_para_posfixa`) — Shunting-yard

Com a expressão validada, ela é convertida da notação **infixa** (`2 + 3 * 4`) para a **pós-fixa** ou notação polonesa reversa (`2 3 4 * +`), usando o **algoritmo Shunting-yard de Dijkstra**.

Regras:

1. **Número** → vai direto para a saída.
2. **`(`** → empilha.
3. **`)`** → desempilha para a saída até encontrar o `(` correspondente (que é descartado).
4. **Operador** → enquanto o topo da pilha tiver precedência **maior**, ou **igual** com o operador atual sendo associativo à esquerda, desempilha o topo para a saída. Depois empilha o operador atual.
5. **Fim** → desempilha tudo para a saída.

### Tabela de precedência

| Operador | Precedência | Associatividade |
|---|---|---|
| `+` `-` unários (`pos`, `neg`) | 3 | direita |
| `*` `/` | 2 | esquerda |
| `+` `-` binários | 1 | esquerda |

A associatividade decide empates: `8 - 3 - 2` é `(8 - 3) - 2` (esquerda), enquanto `- - 2` é `-(-2)` (direita).

### Rastreamento de `2 + 3 * 4`

| Token | Ação | Pilha | Saída |
|---|---|---|---|
| `2` | número → saída | | `2` |
| `+` | pilha vazia → empilha | `+` | `2` |
| `3` | número → saída | `+` | `2 3` |
| `*` | prec(`*`)=2 > prec(`+`)=1 → empilha | `+ *` | `2 3` |
| `4` | número → saída | `+ *` | `2 3 4` |
| fim | desempilha tudo | | `2 3 4 * +` |

Na pós-fixa não existem parênteses nem ambiguidade: a ordem dos operadores já é a ordem de execução.

---

## 4. Construção da árvore sintática abstrata (`construir_arvore`)

A pós-fixa é percorrida da esquerda para a direita com uma pilha de nós:

- **número** → cria uma folha e empilha;
- **operador unário** → desempilha 1 nó, cria o nó `pos`/`neg` com ele como filho e empilha;
- **operador binário** → desempilha 2 nós (primeiro o direito, depois o esquerdo), cria o nó com os dois filhos e empilha.

No final deve sobrar **exatamente um** nó na pilha: a raiz.

Para `2 3 4 * +`:

```
2        → [2]
3        → [2, 3]
4        → [2, 3, 4]
*        → [2, (3*4)]
+        → [(2 + (3*4))]        ◄── raiz
```

```
+
├── 2
└── *
    ├── 3
    └── 4
```

Os nós também usam `union`, pois cada tipo de nó precisa de dados diferentes:

```c
typedef struct No {
    TipoNo tipo;                         /* NUMERO, POSITIVO, NEGACAO, BINARIO */
    union {
        double numero;                   /* folha                */
        struct No *operando;             /* nó unário            */
        struct { char op; int coluna;
                 struct No *esq, *dir; } binario;
    } dado;
} No;
```

---

## 5. Avaliação (`avaliar`)

A árvore é avaliada recursivamente em **pós-ordem**: primeiro os filhos, depois o nó.

- folha → seu valor;
- `neg` → `-filho`; `pos` → `filho`;
- binário → avalia esquerda e direita e aplica o operador.

A divisão por zero é detectada aqui, como **erro de execução**, porque só é possível descobri-la com os valores em mãos (`10 / (5 - 5)` é sintaticamente correta).

---

## Qual tipo de análise sintática foi usado: ascendente ou descendente?

**Ascendente (*bottom-up*), por precedência de operadores.**

| | Descendente (*top-down*) | Ascendente (*bottom-up*) |
|---|---|---|
| Ideia | parte do símbolo inicial `E` e tenta **derivar** a entrada | parte da entrada e **reduz** até chegar em `E` |
| Árvore construída | da raiz para as folhas | das folhas para a raiz |
| Exemplos | descendente recursivo, LL(1) | **precedência de operadores**, LR, SLR, LALR |
| Usado aqui? | não | **sim** |

Por que é ascendente:

1. **Não há uma função por não-terminal.** Um analisador descendente recursivo teria `expr()`, `termo()`, `fator()` chamando umas às outras a partir da raiz `E`. Aqui não existe nada disso.
2. **O Shunting-yard é um analisador de precedência de operadores**, que pertence à família *shift-reduce* (empilha-reduz):
   - empilhar um operador = **shift**;
   - desempilhar um operador para a saída por causa da precedência = **reduce**: aquele operador e seus operandos formam uma subexpressão completa.
3. **A árvore nasce das folhas para a raiz.** Na construção da AST, os números (folhas) são criados primeiro; cada operador **reduz** os nós do topo da pilha a um único nó, até restar só a raiz, exatamente o comportamento de um analisador ascendente.

No exemplo `2 + 3 * 4`, a subárvore `3 * 4` é formada **antes** da raiz `+`: primeiro se reconhece a parte mais interna e só no fim se chega ao símbolo inicial.

A decisão de quando reduzir não vem de uma tabela LR gerada a partir da gramática, mas da **tabela de precedência e associatividade** dos operadores. É isso que caracteriza a análise por **precedência de operadores**, a técnica ascendente mais simples, ideal para expressões aritméticas.

A etapa de validação (`analisador_sintatico`) funciona como um autômato de pilha que verifica a forma da entrada e classifica os operadores unários antes do parsing propriamente dito. Ela não é nem ascendente nem descendente, porque não constrói estrutura nenhuma.

---

## Tratamento de erros

| Tipo | Fase | Exemplos |
|---|---|---|
| Léxico | `analisador_lexico` | `3 $ 4`, `4.5.1`, `.2` |
| Sintático | `analisador_sintatico` | `1 2`, `2 * (3 + 4`, `()`, `3 +` |
| Execução | `avaliar` | `10 / (5 - 5)` |

Cada erro mostra a expressão, um `^` sob a coluna do problema e a mensagem:

```
  2 * (3 + 4
      ^
  Erro sintático na coluna 5: '(' sem ')' correspondente
```

As fases léxica e sintática reportam **todos** os erros encontrados; se uma fase falha, as seguintes não são executadas.

---

## Estruturas de dados

| Estrutura | Uso |
|---|---|
| `ListaTokens` (vetor dinâmico) | saída do léxico, do sintático e da pós-fixa |
| `ListaErros` (vetor dinâmico) | acúmulo de erros léxicos/sintáticos |
| `Pilha` (lista encadeada de `ItemPilha`) | parênteses no sintático, operadores no Shunting-yard, nós na construção da AST |
| `No` (árvore binária com `union`) | árvore sintática abstrata |

`ItemPilha` é uma `union` de `int`, `Token` e `No *`, o que permite usar **uma única implementação de pilha** para os três usos.

Toda a memória é alocada dinamicamente e liberada ao final do processamento de cada expressão, inclusive nos caminhos de erro.

---

## Suporte a UTF-8 no Windows

No Windows, o console não entrega UTF-8 corretamente pela entrada padrão. Por isso, quando compilado com `_WIN32`:

- a saída usa `SetConsoleOutputCP(CP_UTF8)`, para acentos e os caracteres da árvore (`├──`);
- a entrada é lida com `ReadConsoleW` (UTF-16) e convertida para UTF-8 com `WideCharToMultiByte`;
- se a entrada for redirecionada de um arquivo (`analisador.exe < entrada.txt`), é usada a leitura comum com `getchar`.

---

## Limitações

- Apenas os quatro operadores básicos; sem potência, funções ou variáveis.
- Números em notação científica (`1e3`) não são aceitos.
- Os números são `double`, sujeitos aos arredondamentos de ponto flutuante.

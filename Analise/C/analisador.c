#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef enum {
    NUMERO,
    MAIS,
    MENOS,
    VEZES,
    DIVIDIR,
    ABRE_PAREN,
    FECHA_PAREN,
    MAIS_UNARIO,
    MENOS_UNARIO
} TipoToken;

typedef struct {
    TipoToken tipo;
    int coluna;
    union {
        double numero;
        char simbolo;
    } valor;
} Token;

typedef struct {
    Token *itens;
    int tamanho;
    int capacidade;
} ListaTokens;

typedef enum {
    ERRO_LEXICO,
    ERRO_SINTATICO,
    ERRO_EXECUCAO
} TipoErro;

typedef struct {
    TipoErro tipo;
    int coluna;
    char mensagem[160];
} Erro;

typedef struct {
    Erro *itens;
    int tamanho;
    int capacidade;
} ListaErros;

typedef enum {
    NO_NUMERO,
    NO_POSITIVO,
    NO_NEGACAO,
    NO_BINARIO
} TipoNo;

typedef struct No {
    TipoNo tipo;
    union {
        double numero;
        struct No *operando;
        struct {
            char op;
            int coluna;
            struct No *esq;
            struct No *dir;
        } binario;
    } dado;
} No;

typedef union {
    int coluna;
    Token token;
    No *no;
} ItemPilha;

typedef struct NoPilha {
    ItemPilha valor;
    struct NoPilha *abaixo;
} NoPilha;

typedef struct {
    NoPilha *topo;
} Pilha;

static void *xmalloc(size_t tamanho) {
    void *p = malloc(tamanho);
    if(p == NULL) {
        fprintf(stderr, "Falha ao alocar memória\n");
        exit(EXIT_FAILURE);
    }
    return p;
}

static void *xrealloc(void *antigo, size_t tamanho) {
    void *p = realloc(antigo, tamanho);
    if(p == NULL) {
        fprintf(stderr, "Falha ao alocar memória\n");
        exit(EXIT_FAILURE);
    }
    return p;
}

static void pilha_iniciar(Pilha *p) {
    p->topo = NULL;
}

static void pilha_empilhar(Pilha *p, ItemPilha valor) {
    NoPilha *no = xmalloc(sizeof(NoPilha));
    no->valor = valor;
    no->abaixo = p->topo;
    p->topo = no;
}

static int pilha_desempilhar(Pilha *p, ItemPilha *valor) {
    if(p->topo == NULL) {
        return 0;
    }
    NoPilha *no = p->topo;
    if(valor != NULL) {
        *valor = no->valor;
    }
    p->topo = no->abaixo;
    free(no);
    return 1;
}

static const ItemPilha *pilha_topo(const Pilha *p) {
    return p->topo != NULL ? &p->topo->valor : NULL;
}

static void pilha_liberar(Pilha *p) {
    while(pilha_desempilhar(p, NULL)){
    }
}

static void tokens_adicionar(ListaTokens *l, Token t) {
    if(l->tamanho == l->capacidade) {
        l->capacidade = l->capacidade ? l->capacidade * 2 : 8;
        l->itens = xrealloc(l->itens, (size_t)l->capacidade * sizeof(Token));
    }
    l->itens[l->tamanho++] = t;
}

static void erro_vdefinir(Erro *e, TipoErro tipo, int coluna, const char *formato, va_list args) {
    e->tipo = tipo;
    e->coluna = coluna;
    vsnprintf(e->mensagem, sizeof(e->mensagem), formato, args);
}

static void erro_definir(Erro *e, TipoErro tipo, int coluna, const char *formato, ...) {
    va_list args;
    va_start(args, formato);
    erro_vdefinir(e, tipo, coluna, formato, args);
    va_end(args);
}

static void erros_adicionar(ListaErros *l, TipoErro tipo, int coluna, const char *formato, ...) {
    if(l->tamanho == l->capacidade) {
        l->capacidade = l->capacidade ? l->capacidade * 2 : 4;
        l->itens = xrealloc(l->itens, (size_t)l->capacidade * sizeof(Erro));
    }
    va_list args;
    va_start(args, formato);
    erro_vdefinir(&l->itens[l->tamanho++], tipo, coluna, formato, args);
    va_end(args);
}

static void erros_ordenar(ListaErros *l) {
    for(int i = 1; i < l->tamanho; i++) {
        Erro atual = l->itens[i];
        int j = i - 1;
        while(j >= 0 && l->itens[j].coluna > atual.coluna) {
            l->itens[j + 1] = l->itens[j];
            j--;
        }
        l->itens[j + 1] = atual;
    }
}

static void formatar(double v, char *buf, size_t n) {
    if(v == floor(v) && fabs(v) < 1e15) {
        snprintf(buf, n, "%lld", (long long)v);
        return;
    }
    for(int precisao = 1; precisao <= 17; precisao++) {
        snprintf(buf, n, "%.*g", precisao, v);
        if(strtod(buf, NULL) == v) {
            return;
        }
    }
}

static const char *token_nome(TipoToken tipo) {
    switch(tipo) {
        case NUMERO: return "NUMERO";
        case MAIS: return "MAIS";
        case MENOS: return "MENOS";
        case VEZES: return "VEZES";
        case DIVIDIR: return "DIVIDIR";
        case ABRE_PAREN: return "ABRE_PAREN";
        case FECHA_PAREN: return "FECHA_PAREN";
        case MAIS_UNARIO: return "MAIS_UNARIO";
        case MENOS_UNARIO: return "MENOS_UNARIO";
    }
    return "";
}

static void token_texto(const Token *t, char *buf, size_t n) {
    if(t->tipo == NUMERO) {
        formatar(t->valor.numero, buf, n);
    } else {
        snprintf(buf, n, "%c", t->valor.simbolo);
    }
}

static int precedencia(TipoToken tipo) {
    switch(tipo) {
        case MAIS_UNARIO:
        case MENOS_UNARIO:
            return 3;
        case VEZES:
        case DIVIDIR:
            return 2;
        case MAIS:
        case MENOS:
            return 1;
        default:
            return 0;
    }
}

static int associativo_direta(TipoToken tipo) {
    return tipo == MAIS_UNARIO || tipo == MENOS_UNARIO;
}

static int tipo_simples(char c, TipoToken *tipo) {
    switch(c) {
        case '+': *tipo = MAIS; return 1;
        case '-': *tipo = MENOS; return 1;
        case '*': *tipo = VEZES; return 1;
        case '/': *tipo = DIVIDIR; return 1;
        case '(': *tipo = ABRE_PAREN; return 1;
        case ')': *tipo = FECHA_PAREN; return 1;
        default: return 0;
    }
}

static size_t tamanho_utf8(unsigned char c) {
    if(c < 0x80) return 1;
    if((c & 0xE0) == 0xC0) return 2;
    if((c & 0xF0) == 0xE0) return 3;
    if((c & 0xF8) == 0xF0) return 4;
    return 1;
}

static int analisador_lexico(const char *entrada, ListaTokens *tokens, ListaErros *erros) {
    size_t n = strlen(entrada);
    size_t i = 0;
    int coluna = 0;

    while(i < n) {
        unsigned char c = (unsigned char)entrada[i];
        Token t;
        coluna++;
        t.coluna = coluna;

        if(tipo_simples((char)c, &t.tipo)) {
            t.valor.simbolo = (char)c;
            tokens_adicionar(tokens, t);
            i++;
        } else if(isspace(c)) {
            i++;
        } else if(isdigit(c) || c == '.') {
            size_t inicio = i;
            int pontos = 0;
            while(i < n && (isdigit((unsigned char)entrada[i]) || entrada[i] == '.')) {
                if(entrada[i] == '.') {
                    pontos++;
                }
                i++;
            }
            size_t tam = i - inicio;
            char *lexema = xmalloc(tam + 1);
            memcpy(lexema, entrada + inicio, tam);
            lexema[tam] = '\0';

            int valido = lexema[0] != '.' && lexema[tam - 1] != '.' && pontos <= 1;
            char *fim;
            double v = strtod(lexema, &fim);

            if(valido && *fim == '\0') {
                t.tipo = NUMERO;
                t.valor.numero = v;
                tokens_adicionar(tokens, t);
            } else {
                erros_adicionar(erros, ERRO_LEXICO, coluna, "número mal formado '%s'", lexema);
            }
            coluna += (int)tam - 1;
            free(lexema);
        } else {
            size_t tam = tamanho_utf8(c);
            if(i + tam > n) {
                tam = n - i;
            }
            erros_adicionar(erros, ERRO_LEXICO, coluna, "caractere inválido '%.*s'", (int)tam, entrada + 1);
            i += tam;
        }
    }

    return erros->tamanho == 0;
}

static int analisador_sintatico(const ListaTokens *tokens, ListaTokens *saida, ListaErros *erros) {
    if(tokens->tamanho == 0) {
        erros_adicionar(erros, ERRO_SINTATICO, 1, "expressão vazia");
        return 0;
    }

    Pilha abertos;
    pilha_iniciar(&abertos);
    int espera_operando = 1;
    int tem_anterior = 0;
    Token anterior;
    char ta[64], tt[64];

    for(int i = 0; i < tokens->tamanho; i++) {
        Token t = tokens->itens[i];
        Token atual = t;
        token_texto(&t, tt, sizeof(tt));
        if(tem_anterior) {
            token_texto(&anterior, ta, sizeof(ta));
        }

        switch(t.tipo) {
            case NUMERO:
                if(!espera_operando) {
                    erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "operador esperado antes de '%s'", tt);
                }
                espera_operando = 0;
                break;

            case ABRE_PAREN:
                if(!espera_operando) {
                    erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "operador esperado antes de '('");
                }
                pilha_empilhar(&abertos, (ItemPilha){ .coluna = t.coluna });
                espera_operando = 1;
                break;

            case FECHA_PAREN:
                if(espera_operando) {
                    if(tem_anterior && anterior.tipo == ABRE_PAREN) {
                        erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "parênteses vazios '()'");
                    } else if(tem_anterior) {
                        erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "operando esperado entre '%s' e ')'", ta);
                    } else {
                        erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "operando esperado antes de ')'");
                    }
                }
                if(!pilha_desempilhar(&abertos, NULL)) {
                    erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "')' sem '(' correspondente");
                }
                espera_operando = 0;
                break;

            default:
                if(espera_operando && (t.tipo == MAIS || t.tipo == MAIS_UNARIO)) {
                    atual.tipo = MAIS_UNARIO;
                } else if(espera_operando && (t.tipo == MENOS || t.tipo == MENOS_UNARIO)) {
                    atual.tipo = MENOS_UNARIO;
                } else {
                    if(espera_operando) {
                        if(tem_anterior) {
                            erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "operando esperado entre '%s' e '%s'", ta, tt);
                        } else {
                            erros_adicionar(erros, ERRO_SINTATICO, t.coluna, "expressão não pode começar com '%s'", tt);
                        }
                    }
                    espera_operando = 1;
                }
                break;
        }

        tokens_adicionar(saida, atual);
        anterior = atual;
        tem_anterior = 1;
    }

    if(espera_operando && tem_anterior) {
        token_texto(&anterior, ta, sizeof(ta));
        erros_adicionar(erros, ERRO_SINTATICO, anterior.coluna, "expressão incompleta: operando esperado após '%s'", ta);
    }

    ItemPilha item;
    while(pilha_desempilhar(&abertos, &item)) {
        erros_adicionar(erros, ERRO_SINTATICO, item.coluna, "'(' sem ')' correspondente");
    }

    if(erros->tamanho == 0) {
        return 1;
    }
    erros_ordenar(erros);
    return 0;
}

static int infixa_para_posfixa(const ListaTokens *tokens, ListaTokens *saida, Erro *erro) {
    Pilha pilha;
    pilha_iniciar(&pilha);

    for(int i = 0; i < tokens->tamanho; i++) {
        Token t = tokens->itens[i];

        switch(t.tipo) {
            case NUMERO:
                tokens_adicionar(saida, t);
                break;

            case ABRE_PAREN:
                pilha_empilhar(&pilha, (ItemPilha){ .token = t});
                break;

            case FECHA_PAREN:
                for(;;) {
                    ItemPilha topo;
                    if(!pilha_desempilhar(&pilha, &topo)) {
                        erro_definir(erro, ERRO_SINTATICO, t.coluna, "')' sem '(' correspondente");
                        pilha_liberar(&pilha);
                        return 0;
                    }
                    if(topo.token.tipo == ABRE_PAREN) {
                        break;
                    }
                    tokens_adicionar(saida, topo.token);
                }
                break;

            default: {
                const ItemPilha *topo;
                while((topo = pilha_topo(&pilha)) != NULL) {
                    Token tp = topo->token;
                    int p_topo = precedencia(tp.tipo);
                    int p_atual = precedencia(t.tipo);
                    int desempilha = tp.tipo != ABRE_PAREN && (p_topo > p_atual || (p_topo == p_atual && !associativo_direta(t.tipo)));
                    if(!desempilha) {
                        break;
                    }
                    pilha_desempilhar(&pilha, NULL);
                    tokens_adicionar(saida, tp);
                }
                pilha_empilhar(&pilha, (ItemPilha){ .token = t });
                break;
            }
        }
    }

    ItemPilha topo;
    while(pilha_desempilhar(&pilha, &topo)) {
        if(topo.token.tipo == ABRE_PAREN) {
            erro_definir(erro, ERRO_SINTATICO, topo.token.coluna, "'(' sem ')' correspondente");
            pilha_liberar(&pilha);
            return 0;
        }
        tokens_adicionar(saida, topo.token);
    }

    return 1;
}

static void imprimir_posfixa(const ListaTokens *posfixa) {
    char buf[64];
    for(int i = 0; i < posfixa->tamanho; i++) {
        const Token *t = &posfixa->itens[i];
        if(i > 0) {
            printf(" ");
        }
        if(t->tipo == MAIS_UNARIO) {
            printf("pos");
        } else if(t->tipo == MENOS_UNARIO) {
            printf("neg");
        } else {
            token_texto(t, buf, sizeof(buf));
            printf("%s", buf);
        }
    }
}

static No *no_novo(TipoNo tipo) {
    No *no = xmalloc(sizeof(No));
    no->tipo = tipo;
    return no;
}

static void arvore_liberar(No *no) {
    if(no == NULL) {
        return;
    }
    switch(no->tipo) {
        case NO_POSITIVO:
        case NO_NEGACAO:
            arvore_liberar(no->dado.operando);
            break;
        case NO_BINARIO:
            arvore_liberar(no->dado.binario.esq);
            arvore_liberar(no->dado.binario.dir);
            break;
        case NO_NUMERO:
            break;
    }
    free(no);
}

static void operando_faltando(Erro *erro, const Token *t) {
    char buf[64];
    token_texto(t, buf, sizeof(buf));
    erro_definir(erro, ERRO_SINTATICO, t->coluna, "operando faltando para '%s'", buf);
}

static int construir_arvore(const ListaTokens *posfixa, No **raiz, Erro *erro) {
    Pilha pilha;
    pilha_iniciar(&pilha);
    ItemPilha item;

    for(int i = 0; i < posfixa->tamanho; i++) {
        const Token *t = &posfixa->itens[i];

        switch(t->tipo) {
            case NUMERO: {
                No *no = no_novo(NO_NUMERO);
                no->dado.numero = t->valor.numero;
                pilha_empilhar(&pilha, (ItemPilha){ .no = no });
                break;
            }

            case MAIS_UNARIO:
            case MENOS_UNARIO: {
                ItemPilha operando;
                if(!pilha_desempilhar(&pilha, &operando)) {
                    operando_faltando(erro, t);
                    goto falha;
                }
                No *no = no_novo(t->tipo == MAIS_UNARIO ? NO_POSITIVO : NO_NEGACAO);
                no->dado.operando = operando.no;
                pilha_empilhar(&pilha, (ItemPilha){ .no = no });
                break;
            }

            case MAIS:
            case MENOS:
            case VEZES:
            case DIVIDIR: {
                ItemPilha dir, esq;
                if(!pilha_desempilhar(&pilha, &dir)) {
                    operando_faltando(erro, t);
                    goto falha;
                }
                if(!pilha_desempilhar(&pilha, &esq)) {
                    arvore_liberar(dir.no);
                    operando_faltando(erro, t);
                    goto falha;
                }
                No *no = no_novo(NO_BINARIO);
                no->dado.binario.op = t->valor.simbolo;
                no->dado.binario.coluna = t->coluna;
                no->dado.binario.esq = esq.no;
                no->dado.binario.dir = dir.no;
                pilha_empilhar(&pilha, (ItemPilha){ .no = no });
                break;
            }

            case ABRE_PAREN:
            case FECHA_PAREN:
                erro_definir(erro, ERRO_SINTATICO, t->coluna, "parêntese inesperado na notação pós-fixa");
                goto falha;
        }
    }

    if(!pilha_desempilhar(&pilha, &item)) {
        erro_definir(erro, ERRO_SINTATICO, 1, "expressão vazia");
        goto falha;
    }
    if(pilha_topo(&pilha) != NULL) {
        arvore_liberar(item.no);
        erro_definir(erro, ERRO_SINTATICO, 1, "operandos sobrando sem operador");
        goto falha;
    }

    *raiz = item.no;
    return 1;

    falha:
    while(pilha_desempilhar(&pilha, &item)) {
        arvore_liberar(item.no);
    }
    return 0;
}

static int avaliar(const No *no, double *resultado, Erro *erro) {
    double a, b;

    switch(no->tipo) {
        case NO_NUMERO:
            *resultado = no->dado.numero;
            return 1;

        case NO_POSITIVO:
            return avaliar(no->dado.operando, resultado, erro);

        case NO_NEGACAO:
            if(!avaliar(no->dado.operando, &a, erro)) {
                return 0;
            }
            *resultado = -a;
            return 1;

        case NO_BINARIO:
            if(!avaliar(no->dado.binario.esq, &a, erro) || !avaliar(no->dado.binario.dir, &b, erro)) {
                return 0;
            }
            switch(no->dado.binario.op) {
                case '+': *resultado = a + b; return 1;
                case '-': *resultado = a - b; return 1;
                case '*': *resultado = a * b; return 1;
                default:
                    if(b == 0.0) {
                        erro_definir(erro, ERRO_EXECUCAO, no->dado.binario.coluna, "divisão por zero");
                        return 0;
                    }
                    *resultado = a / b;
                    return 1;
            }
    }
    return 0;
}

static void no_rotulo(const No *no, char *buf, size_t n) {
    switch(no->tipo) {
        case NO_NUMERO: formatar(no->dado.numero, buf, n); break;
        case NO_POSITIVO: snprintf(buf, n, "pos"); break;
        case NO_NEGACAO: snprintf(buf, n, "neg"); break;
        case NO_BINARIO: snprintf(buf, n, "%c", no->dado.binario.op); break;
    }
}

static void arvore_desenhar(const No *no, const char *prefixo, int raiz, int ultimo) {
    char rotulo[64];
    char *novo_prefixo;
    no_rotulo(no, rotulo, sizeof(rotulo));

    if(raiz) {
        printf("%s\n", rotulo);
        novo_prefixo = xmalloc(1);
        novo_prefixo[0] = '\0';
    } else {
        printf("%s%s%s\n", prefixo, ultimo ? "└── " : "├── ", rotulo);
        const char *extensao = ultimo ? "    " : "│   ";
        size_t a = strlen(prefixo);
        size_t b = strlen(extensao);
        novo_prefixo = xmalloc(a + b + 1);
        memcpy(novo_prefixo, prefixo, a);
        memcpy(novo_prefixo + a, extensao, b + 1);
    }

    switch(no->tipo) {
        case NO_POSITIVO:
        case NO_NEGACAO:
            arvore_desenhar(no->dado.operando, novo_prefixo, 0, 1);
            break;
        case NO_BINARIO:
            arvore_desenhar(no->dado.binario.esq, novo_prefixo, 0, 0);
            arvore_desenhar(no->dado.binario.dir, novo_prefixo, 0, 1);
            break;
        case NO_NUMERO:
            break;
    }

    free(novo_prefixo);
}

static void imprimir_erro(const Erro *e) {
    const char *nome = "";
    switch(e->tipo) {
        case ERRO_LEXICO: nome = "Erro léxico"; break;
        case ERRO_SINTATICO: nome = "Erro sintático"; break;
        case ERRO_EXECUCAO: nome = "Erro execução"; break;
    }
    printf("%s na coluna %d: %s", nome, e->coluna, e->mensagem);
}

static void mostrar_erros(const char *expressao, const Erro *erros, int quantidade) {
    for(int i = 0; i < quantidade; i++) {
        int espacos = erros[i].coluna > 0 ? erros[i].coluna - 1 : 0;
        printf("  %s\n", expressao);
        printf("  %*s^\n", espacos, "");
        printf("  ");
        imprimir_erro(&erros[i]);
        printf("\n");
    }
}

static void processar(const char *expressao) {
    ListaTokens tokens = {0};
    ListaTokens sintaticos = {0};
    ListaTokens posfixa = {0};
    ListaErros erros = {0};
    No *arvore = NULL;
    Erro erro;
    double valor;
    char buf[64];

    if(!analisador_lexico(expressao, &tokens, &erros)) {
        mostrar_erros(expressao, erros.itens, erros.tamanho);
        goto fim;
    }

    printf("Tokens:   ");
    for(int i = 0; i < tokens.tamanho; i++) {
        token_texto(&tokens.itens[i], buf, sizeof(buf));
        printf("%s<%s, %s>", i > 0 ? " " : "", token_nome(tokens.itens[i].tipo), buf);
    }
    printf("\n");

    if(!analisador_sintatico(&tokens, &sintaticos, &erros)) {
        mostrar_erros(expressao, erros.itens, erros.tamanho);
        goto fim;
    }

    if(!infixa_para_posfixa(&sintaticos, &posfixa, &erro)) {
        mostrar_erros(expressao, &erro, 1);
        goto fim;
    }
    printf("Pós-fixa: ");
    imprimir_posfixa(&posfixa);
    printf("\n");

    if(!construir_arvore(&posfixa, &arvore, &erro)) {
        mostrar_erros(expressao, &erro, 1);
        goto fim;
    }
    printf("Árvore sintática abstrata:\n");
    arvore_desenhar(arvore, "", 1, 1);

    if(avaliar(arvore, &valor, &erro)) {
        formatar(valor, buf, sizeof(buf));
        printf("Resultado: %s\n", buf);
    } else {
        mostrar_erros(expressao, &erro, 1);
    }

    fim:
    free(tokens.itens);
    free(sintaticos.itens);
    free(posfixa.itens);
    free(erros.itens);
    arvore_liberar(arvore);
}

static char *ler_linha_padrao(void) {
    size_t capacidade = 128;
    size_t tamanho = 0;
    char *buf = xmalloc(capacidade);
    int c;

    while((c = getchar()) != EOF && c != '\n') {
        if(tamanho + 1 >= capacidade) {
            capacidade *= 2;
            buf = xrealloc(buf, capacidade);
        }
        buf[tamanho++] = (char)c;
    }

    if(c == EOF && tamanho == 0) {
        free(buf);
        return NULL;
    }

    buf[tamanho] = '\0';
    return buf;
}

#ifdef _WIN32
static char *ler_linha(void) {
    HANDLE entrada = GetStdHandle(STD_INPUT_HANDLE);
    DWORD modo;

    if(entrada == INVALID_HANDLE_VALUE || !GetConsoleMode(entrada, &modo)) {
        return ler_linha_padrao();
    }

    size_t capacidade = 128;
    size_t tamanho = 0;
    wchar_t *largo = xmalloc(capacidade * sizeof(wchar_t));

    for(;;) {
        wchar_t c;
        DWORD lidos = 0;

        if(!ReadConsoleW(entrada, &c, 1, &lidos, NULL) || lidos == 0) {
            if(tamanho == 0) {
                free(largo);
                return NULL;
            }
            break;
        }
        if(c == L'\n') {
            break;
        }
        if(c == L'\r') {
            continue;
        }
        if(c == 0x1A && tamanho == 0) {
            free(largo);
            return NULL;
        }
        if(tamanho + 1 >= capacidade) {
            capacidade *= 2;
            largo = xrealloc(largo, capacidade * sizeof(wchar_t));
        }
        largo[tamanho++] = c;
    }

    largo[tamanho] = L'\0';

    int bytes = WideCharToMultiByte(CP_UTF8, 0, largo, -1, NULL, 0, NULL, NULL);
    if(bytes <= 0) {
        free(largo);
        return NULL;
    }

    char *buf = xmalloc((size_t)bytes);
    WideCharToMultiByte(CP_UTF8, 0, largo, -1, buf, bytes, NULL, NULL);
    free(largo);
    return buf;
}
#else
static char *ler_linha(void) {
    return ler_linha_padrao();
}
#endif

static char *aparar(char *s) {
    while(isspace((unsigned char)*s)) {
        s++;
    }
    size_t n = strlen(s);
    while(n > 0 && isspace((unsigned char)s[n - 1])) {
        s[--n] = '\0';
    }
    return s;
}

static int igual_sem_caixa(const char *a, const char *b) {
    while(*a && *b) {
        if(tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == *b;
}

int main(void) {
    #ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    #endif

    printf("Analisador de expressões (+, -, *, /, parênteses). Digite 'sair' para encerrar.\n");

    for(;;) {
        printf("\nExpressão: ");
        fflush(stdout);

        char *linha = ler_linha();
        if(linha == NULL) {
            break;
        }

        char *expressao = aparar(linha);

        if(igual_sem_caixa(expressao, "sair")) {
            free(linha);
            break;
        }
        if(*expressao != '\0') {
            processar(expressao);
        }
        free(linha);
    }

    return 0;
}

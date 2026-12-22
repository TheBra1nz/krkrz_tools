// 全ツール共通の画面。何をどこに置くかは C++ (src/Gui.cpp) が決めて届けるので、ここは届いた箱を描き、
// 押されたボタンの id を返すだけにする。ツールを足すときにここを直す必要は無い。
// クラス名はコンパイル時に文字列リテラルから拾われる。つなげて作らず、全体をリテラルで書いて三項演算子で切り替える
// ("does not compile: unknown utility" の警告が出たら、その文字列は全体が効いていない)
import { createSignal, Index, Match, Show, Switch } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";

type Tone = "fg" | "muted" | "ok" | "bad" | "warn";
type Cell = { x: number; w: number; t: string; c: Tone; r: boolean; b: boolean; id?: string; sel?: boolean; foc?: boolean };
type Row = { n: number; y: number; sel: boolean; cells: Cell[] };
type CanvasText = { x: number; y: number; w: number; t: string; c: string };
type Option = { id: string; t: string; val: boolean };
type Item = {
  k: "title" | "text" | "head" | "line" | "btn" | "check" | "select" | "tab" | "field" | "bar" | "table" | "vbar" | "popup" | "canvas";
  x: number; y: number; w: number; h: number;
  t?: string; c?: Tone; b?: boolean;
  id?: string; on?: boolean; pri?: boolean; foc?: boolean;         // btn / field / check / select / tab
  val?: boolean; ph?: string; opts?: Option[];                     // check・tab / field / popup
  tx?: number; sx?: number; sw?: number; px?: number; pw?: number; cx?: number;   // field: 文字・選択・変換中・カーソル
  bx?: number; bw?: number;                                        // bar
  headH?: number; head?: Cell[]; rows?: Row[]; barY?: number; barH?: number;      // table
  texts?: CanvasText[];                                            // canvas
};
type State = { width: number; height: number; dark: boolean; items: Item[] };
type Command = { type: "press"; id: string };

const initial: State = { width: 900, height: 640, dark: false, items: [] };
const [s, setS] = createSignal<State>(initial);
const dark = () => s().dark;

const LIGHT = { fg: "#1d2129", muted: "#69707d", ok: "#1f8a4c", bad: "#c7362f", warn: "#b7791f",
  panel: "#ffffff", line: "#d9dde3", accent: "#2f6fde", select: "#bcd3fa", bar: "#b4bac4" };
const DARK = { fg: "#e4e6ea", muted: "#9aa1ad", ok: "#4cc27f", bad: "#f0716a", warn: "#e2b04f",
  panel: "#1f2227", line: "#343941", accent: "#6b9cf0", select: "#2f4a78", bar: "#565d69" };
const pal = () => (dark() ? DARK : LIGHT);

const box = (i: { x: number; y: number; w: number; h: number }) =>
  ({ insetL: i.x, insetT: i.y, width: i.w, height: i.h });

function Title(props: { i: Item }) {
  return (
    <View class="absolute flex-col overflow-hidden" style={{ ...box(props.i), bgColor: pal().panel }}>
      <View class="flex-1 flex-row items-center px-4">
        <Text class="text-base font-bold" style={{ textColor: pal().fg }}>{props.i.t ?? ""}</Text>
      </View>
      <View class="h-[1] shrink-0" style={{ bgColor: pal().line }} />
    </View>
  );
}

function Label(props: { i: Item }) {
  return (
    <View class="absolute overflow-hidden" style={box(props.i)}>
      <Text class={props.i.b ? "text-sm font-bold" : "text-sm"} style={{ textColor: pal()[props.i.c ?? "fg"] }}>
        {props.i.t ?? ""}
      </Text>
    </View>
  );
}

function Button(props: { i: Item; send: (c: Command) => void }) {
  const i = () => props.i;
  const cls = () =>
    i().pri
      ? !i().on ? "absolute rounded-md items-center justify-center opacity-50 bg-[#2f6fde]"
        : i().foc ? "absolute rounded-md items-center justify-center border-2 border-[#93b8ff] bg-[#2f6fde] hover:bg-[#4a83e6] active:bg-[#2559b8]"
          : "absolute rounded-md items-center justify-center bg-[#2f6fde] hover:bg-[#4a83e6] active:bg-[#2559b8]"
      : dark()
        ? !i().on ? "absolute rounded-md items-center justify-center opacity-50 border border-[#343941] bg-[#1f2227]"
          : i().foc ? "absolute rounded-md items-center justify-center border-2 border-[#6b9cf0] bg-[#1f2227] hover:bg-[#2a2e35] active:bg-[#343941]"
            : "absolute rounded-md items-center justify-center border border-[#343941] bg-[#1f2227] hover:border-[#6b9cf0] active:bg-[#343941]"
        : !i().on ? "absolute rounded-md items-center justify-center opacity-50 border border-[#d9dde3] bg-[#ffffff]"
          : i().foc ? "absolute rounded-md items-center justify-center border-2 border-[#2f6fde] bg-[#ffffff] hover:bg-[#f0f4fc] active:bg-[#dfe8fa]"
            : "absolute rounded-md items-center justify-center border border-[#d9dde3] bg-[#ffffff] hover:border-[#2f6fde] active:bg-[#dfe8fa]";
  return (
    <View class={cls()} style={box(i())} focusable onPress={() => { if (i().on) props.send({ type: "press", id: i().id ?? "" }); }}>
      <Text class="text-sm" style={{ textColor: i().pri ? "#ffffff" : pal().fg }}>{i().t ?? ""}</Text>
    </View>
  );
}

/** 1 行の文字の欄。見た目だけ (文字・カーソル・クリックの位置は C++ が持つ)。中の箱は枠と余白の分 9px 内側 */
function Field(props: { i: Item }) {
  const i = () => props.i;
  return (
    <View class={i().on ? "absolute" : "absolute opacity-50"} style={box(i())}>
      <View class="absolute rounded-md" style={{ insetL: 0, insetT: 0, width: i().w, height: i().h, bgColor: i().foc ? pal().accent : pal().line }} />
      <View class="absolute rounded-md" style={{ insetL: 1, insetT: 1, width: i().w - 2, height: i().h - 2, bgColor: pal().panel }} />
      <View class="absolute overflow-hidden" style={{ insetL: 8, insetT: 4, width: i().w - 16, height: i().h - 8 }}>
        <Show when={(i().sw ?? 0) > 0}>
          <View class="absolute h-[20]" style={{ insetL: 1 + (i().sx ?? 0), insetT: 1, width: i().sw ?? 0, bgColor: pal().select }} />
        </Show>
        <View class="absolute flex-row" style={{ insetL: 1 + (i().tx ?? 0), insetT: 2 }}>
          <Text class="text-sm" style={{ textColor: i().ph ? pal().muted : pal().fg }}>{i().ph ?? i().t ?? ""}</Text>
        </View>
        <Show when={(i().pw ?? 0) > 0}>
          <View class="absolute h-[1]" style={{ insetL: 1 + (i().px ?? 0), insetT: 20, width: i().pw ?? 0, bgColor: pal().fg }} />
        </Show>
        <Show when={(i().cx ?? -1) >= 0}>
          <View class="absolute w-[1] h-[18]" style={{ insetL: 1 + (i().cx ?? 0), insetT: 2, bgColor: pal().fg }} />
        </Show>
      </View>
    </View>
  );
}

function Bar(props: { i: Item }) {
  return (
    <View class="absolute rounded overflow-hidden" style={{ ...box(props.i), bgColor: pal().line }}>
      <Show when={(props.i.bw ?? 0) > 0}>
        <View class="absolute rounded h-[8]" style={{ insetL: props.i.bx ?? 0, insetT: 0, width: props.i.bw ?? 0, bgColor: pal().accent }} />
      </Show>
    </View>
  );
}

type Send = (c: Command) => void;

function Heading(props: { i: Item }) {
  return (
    <View class="absolute" style={box(props.i)}>
      <View class="absolute" style={{ insetL: 0, insetT: 2, width: props.i.w }}>
        <Text class="text-sm font-bold" style={{ textColor: pal().fg }}>{props.i.t ?? ""}</Text>
      </View>
      <View class="absolute h-[1]" style={{ insetL: 0, insetT: 25, width: props.i.w, bgColor: pal().line }} />
    </View>
  );
}

function Check(props: { i: Item; send: Send }) {
  const i = () => props.i;
  return (
    <View class={i().on ? "absolute flex-row items-center" : "absolute flex-row items-center opacity-50"} style={box(i())}
          focusable onPress={() => { if (i().on) props.send({ type: "press", id: i().id ?? "" }); }}>
      <View class="absolute rounded" style={{ insetL: 0, insetT: 7, width: 16, height: 16, bgColor: i().val || i().foc ? pal().accent : pal().muted }} />
      <Show when={!i().val}>
        <View class="absolute rounded" style={{ insetL: i().foc ? 2 : 1, insetT: i().foc ? 9 : 8, width: i().foc ? 12 : 14, height: i().foc ? 12 : 14, bgColor: pal().panel }} />
      </Show>
      <Show when={i().val}>
        <View class="absolute rounded" style={{ insetL: 5, insetT: 12, width: 6, height: 6, bgColor: "#ffffff" }} />
      </Show>
      <View class="absolute" style={{ insetL: 24, insetT: 6, width: i().w - 24 }}>
        <Text class="text-sm" style={{ textColor: pal().fg }}>{i().t ?? ""}</Text>
      </View>
      <Show when={i().foc}>
        <View class="absolute h-[1]" style={{ insetL: 24, insetT: 25, width: i().w - 26, bgColor: pal().accent }} />
      </Show>
    </View>
  );
}

function Select(props: { i: Item; send: Send }) {
  const i = () => props.i;
  const cls = () => dark()
    ? !i().on ? "absolute rounded-md opacity-50 border border-[#343941] bg-[#1f2227]"
      : i().foc ? "absolute rounded-md border-2 border-[#6b9cf0] bg-[#1f2227]"
        : "absolute rounded-md border border-[#343941] bg-[#1f2227] hover:border-[#6b9cf0]"
    : !i().on ? "absolute rounded-md opacity-50 border border-[#d9dde3] bg-[#ffffff]"
      : i().foc ? "absolute rounded-md border-2 border-[#2f6fde] bg-[#ffffff]"
        : "absolute rounded-md border border-[#d9dde3] bg-[#ffffff] hover:border-[#2f6fde]";
  return (
    <View class={cls()} style={box(i())} focusable onPress={() => { if (i().on) props.send({ type: "press", id: i().id ?? "" }); }}>
      <View class="absolute" style={{ insetL: 9, insetT: 5, width: i().w - 30 }}>
        <Text class="text-sm" style={{ textColor: pal().fg }}>{i().t ?? ""}</Text>
      </View>
      <View class="absolute" style={{ insetL: i().w - 22, insetT: 7, width: 14 }}>
        <Text class="text-xs" style={{ textColor: pal().muted }}>{"▼"}</Text>
      </View>
    </View>
  );
}

function Tab(props: { i: Item; send: Send }) {
  const i = () => props.i;
  return (
    <View class={i().on ? "absolute items-center justify-center" : "absolute items-center justify-center opacity-50"} style={box(i())}
          focusable onPress={() => { if (i().on) props.send({ type: "press", id: i().id ?? "" }); }}>
      <Text class={i().val ? "text-sm font-bold" : "text-sm"} style={{ textColor: i().val ? pal().accent : pal().muted }}>{i().t ?? ""}</Text>
      <Show when={i().val || i().foc}>
        <View class="absolute" style={{ insetL: 0, insetT: i().foc ? 26 : 28, width: i().w, height: i().foc ? 4 : 2, bgColor: pal().accent }} />
      </Show>
    </View>
  );
}

/** 選択の一覧。最後の項目として届くので、いつも最前面になる */
function Popup(props: { i: Item; send: Send }) {
  const i = () => props.i;
  return (
    <View class="absolute" style={box(i())}>
      <View class="absolute rounded-md" style={{ insetL: 0, insetT: 0, width: i().w, height: i().h, bgColor: pal().accent }} />
      <View class="absolute rounded-md" style={{ insetL: 1, insetT: 1, width: i().w - 2, height: i().h - 2, bgColor: pal().panel }} />
      <Index each={i().opts ?? []}>
        {(o, n) => (
          <View class={o().val
              ? dark() ? "absolute h-[28] bg-[#2f4a78] hover:bg-[#2f4a78]" : "absolute h-[28] bg-[#dfe8fa] hover:bg-[#dfe8fa]"
              : dark() ? "absolute h-[28] bg-[#1f2227] hover:bg-[#2a2e35]" : "absolute h-[28] bg-[#ffffff] hover:bg-[#f0f4fc]"}
                style={{ insetL: 1, insetT: 4 + n * 28, width: i().w - 2 }}
                focusable onPress={() => props.send({ type: "press", id: o().id })}>
            <View class="absolute" style={{ insetL: 10, insetT: 5, width: i().w - 20 }}>
              <Text class="text-sm" style={{ textColor: pal().fg }}>{o().t}</Text>
            </View>
          </View>
        )}
      </Index>
    </View>
  );
}

function CellText(props: { c: Cell }) {
  return <Text class={props.c.b ? "text-sm font-bold" : "text-sm"} style={{ textColor: props.c.id ? pal().accent : pal()[props.c.c] }}>{props.c.t}</Text>;
}

function CellView(props: { c: Cell; send?: Send }) {
  return (
    <Show when={props.c.id} fallback={
      <View class={props.c.r ? "absolute h-[26] flex-row items-center justify-end overflow-hidden" : "absolute h-[26] flex-row items-center overflow-hidden"}
            style={{ insetL: props.c.x, insetT: 0, width: props.c.w }}>
        <CellText c={props.c} />
      </View>
    }>
      <View class={dark() ? "absolute h-[26] bg-[#1f2227] hover:bg-[#2f4a78]" : "absolute h-[26] bg-[#ffffff] hover:bg-[#dfe8fa]"}
            style={{ insetL: props.c.x, insetT: 0, width: props.c.w }}
            focusable onPress={() => props.send?.({ type: "press", id: props.c.id ?? "" })}>
        <View class="absolute overflow-hidden" style={{ insetL: 0, insetT: 4, width: props.c.w }}><CellText c={props.c} /></View>
        <Show when={props.c.sel}>
          <View class="absolute" style={{ insetL: props.c.w - 16, insetT: 6, width: 14 }}>
            <Text class="text-xs" style={{ textColor: pal().muted }}>{"▼"}</Text>
          </View>
        </Show>
        <Show when={props.c.foc}>
          <View class="absolute h-[2]" style={{ insetL: 0, insetT: 23, width: props.c.w, bgColor: pal().accent }} />
        </Show>
      </View>
    </Show>
  );
}

/** 表。見えている行だけが届く。行に地の色を塗るのは、塗っていない所はポインタが当たらないため。
 *  上端の行は途中から見えるので、見出しを後から重ねて隠す */
function Table(props: { i: Item; send: Send }) {
  const i = () => props.i;
  const headH = () => i().headH ?? 26;
  return (
    <View class="absolute" style={box(i())}>
      <View class="absolute rounded-md" style={{ insetL: 0, insetT: 0, width: i().w, height: i().h, bgColor: pal().line }} />
      <View class="absolute rounded-md overflow-hidden" style={{ insetL: 1, insetT: 1, width: i().w - 2, height: i().h - 2, bgColor: pal().panel }}>
        <View class="absolute overflow-hidden" style={{ insetL: 0, insetT: headH() - 1, width: i().w - 2, height: i().h - headH() - 1 }}>
          <Index each={i().rows ?? []}>
            {(r) => (
              <View class={r().sel
                    ? dark() ? "absolute h-[26] bg-[#2f4a78]" : "absolute h-[26] bg-[#dfe8fa]"
                    : dark() ? "absolute h-[26] bg-[#1f2227] hover:bg-[#2a2e35]" : "absolute h-[26] bg-[#ffffff] hover:bg-[#f0f4fc]"}
                    style={{ insetL: 0, insetT: r().y, width: i().w - 2 }}>
                <Index each={r().cells}>{(c) => <CellView c={c()} send={props.send} />}</Index>
                <View class="absolute h-[1]" style={{ insetL: 0, insetT: 25, width: i().w - 2, bgColor: pal().line }} />
              </View>
            )}
          </Index>
          <Show when={(i().barH ?? 0) > 0}>
            <View class="absolute w-[6] rounded" style={{ insetL: i().w - 10, insetT: i().barY ?? 0, height: i().barH ?? 0, bgColor: pal().bar }} />
          </Show>
        </View>
        <View class="absolute" style={{ insetL: 0, insetT: 0, width: i().w - 2, height: headH() - 1, bgColor: pal().panel }}>
          <Index each={i().head ?? []}>{(c) => <CellView c={c()} />}</Index>
          <View class="absolute h-[1]" style={{ insetL: 0, insetT: headH() - 2, width: i().w - 2, bgColor: pal().line }} />
        </View>
      </View>
    </View>
  );
}

/** ツールが自分で描く領域。図形は C++ がこの奥に描いてあるので、ここは文字だけを重ねる */
function Canvas(props: { i: Item }) {
  return (
    <View class="absolute overflow-hidden" style={box(props.i)}>
      <Index each={props.i.texts ?? []}>
        {(t) => (
          <View class="absolute" style={{ insetL: t().x, insetT: t().y, width: t().w }}>
            <Text class="text-xs" style={{ textColor: t().c }}>{t().t}</Text>
          </View>
        )}
      </Index>
    </View>
  );
}

/** 新しい値のうち、前と同じ所は前の値をそのまま使う。Index は同じ値なら何もしないので、変わった所だけが描き直される
 *  (表やページを送ると位置だけが変わる。文字や色まで設定し直すと、行の多い表で 1 フレームに間に合わない) */
function reuse(a: any, b: any): any {
  if (a === b || !a || !b || typeof a !== "object" || typeof b !== "object") return b;
  let same = true;
  if (Array.isArray(b)) {
    if (!Array.isArray(a)) return b;
    same = a.length === b.length;
    for (let i = 0; i < b.length; i++) {
      if (i < a.length) b[i] = reuse(a[i], b[i]);
      if (b[i] !== a[i]) same = false;
    }
    return same ? a : b;
  }
  let n = 0;
  for (const k in b) {
    n++;
    b[k] = reuse(a[k], b[k]);
    if (b[k] !== a[k]) same = false;
  }
  if (same) for (const _ in a) n--;
  return same && n === 0 ? a : b;
}

function App() {
  const overlay = connectOverlay<State, Command>((v) => setS((old) => reuse(old, { ...initial, ...v })));
  const send = (c: Command) => overlay.send(c);
  return (
    <View class="absolute left-0 top-0 overflow-hidden" style={{ width: s().width, height: s().height }}>
      <Index each={s().items}>
        {(i) => (
          <Switch>
            <Match when={i().k === "title"}><Title i={i()} /></Match>
            <Match when={i().k === "text"}><Label i={i()} /></Match>
            <Match when={i().k === "btn"}><Button i={i()} send={send} /></Match>
            <Match when={i().k === "field"}><Field i={i()} /></Match>
            <Match when={i().k === "head"}><Heading i={i()} /></Match>
            <Match when={i().k === "check"}><Check i={i()} send={send} /></Match>
            <Match when={i().k === "select"}><Select i={i()} send={send} /></Match>
            <Match when={i().k === "tab"}><Tab i={i()} send={send} /></Match>
            <Match when={i().k === "popup"}><Popup i={i()} send={send} /></Match>
            <Match when={i().k === "line"}><View class="absolute" style={{ ...box(i()), bgColor: pal().line }} /></Match>
            <Match when={i().k === "vbar"}><View class="absolute rounded" style={{ ...box(i()), bgColor: pal().bar }} /></Match>
            <Match when={i().k === "bar"}><Bar i={i()} /></Match>
            <Match when={i().k === "canvas"}><Canvas i={i()} /></Match>
            <Match when={i().k === "table"}><Table i={i()} send={send} /></Match>
          </Switch>
        )}
      </Index>
    </View>
  );
}

mount(() => <App />);

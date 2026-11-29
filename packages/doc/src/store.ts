import { produce, setAutoFreeze } from "immer";
import type { EditorState } from "./types.js";

// The document is handed straight to the renderer every frame; freezing it
// would cost a deep walk per edit for no benefit, as nothing mutates it.
setAutoFreeze(false);

/** A mutable view of the editor state, as handed to a command's recipe. */
export type Draft<T> = {
  -readonly [K in keyof T]: T[K] extends readonly (infer U)[]
    ? Draft<U>[]
    : T[K] extends object
      ? Draft<T[K]>
      : T[K];
};

export type Recipe = (draft: Draft<EditorState>) => void;

export interface CommitOptions {
  /** Consecutive commits sharing a merge key collapse into one undo step.
   * Drags use this: one entry for the whole gesture, not one per mouse move. */
  mergeKey?: string;
}

interface UndoEntry {
  readonly label: string;
  readonly before: EditorState;
  readonly after: EditorState;
  readonly mergeKey: string | undefined;
}

export interface StoreChange {
  readonly state: EditorState;
  /** What caused it: a new command, an undo, a redo, or selection only. */
  readonly cause: "commit" | "undo" | "redo" | "select" | "load";
  readonly label: string;
}

export type Listener = (change: StoreChange) => void;

/** The single door through which every document change passes.
 *
 * Undo is snapshot based. `immer` gives structural sharing, so a snapshot
 * costs only the nodes an edit actually touched — the parts of the tree that
 * did not change are the same objects in both snapshots. That makes "every
 * mutation is undoable" a property of the type system rather than a rule
 * people have to remember.
 */
export class DocStore {
  #state: EditorState;
  #undo: UndoEntry[] = [];
  #redo: UndoEntry[] = [];
  #listeners = new Set<Listener>();
  #limit: number;
  /** Set while a drag is open, so merging cannot reach across gestures. */
  #openMergeKey: string | null = null;
  /** The state as it was when last written to disk — drives the dirty flag. */
  #savedState: EditorState;

  constructor(initial: EditorState, undoLimit = 200) {
    this.#state = initial;
    this.#savedState = initial;
    this.#limit = undoLimit;
  }

  get state(): EditorState {
    return this.#state;
  }

  get doc(): EditorState["doc"] {
    return this.#state.doc;
  }

  get selection(): readonly string[] {
    return this.#state.selection;
  }

  subscribe(fn: Listener): () => void {
    this.#listeners.add(fn);
    return () => this.#listeners.delete(fn);
  }

  #emit(cause: StoreChange["cause"], label: string): void {
    const change: StoreChange = { state: this.#state, cause, label };
    for (const fn of [...this.#listeners]) fn(change);
  }

  /** Apply a command. Returns true if anything actually changed. */
  commit(label: string, recipe: Recipe, opts: CommitOptions = {}): boolean {
    const before = this.#state;
    const after = produce(before, recipe as (d: EditorState) => void);
    if (after === before) return false;

    const key = opts.mergeKey;
    const last = this.#undo[this.#undo.length - 1];
    const canMerge =
      key !== undefined && key === this.#openMergeKey && last !== undefined && last.mergeKey === key;

    this.#state = after;
    if (canMerge) {
      this.#undo[this.#undo.length - 1] = { ...last, label, after };
    } else {
      this.#undo.push({ label, before, after, mergeKey: key });
      if (this.#undo.length > this.#limit) this.#undo.shift();
    }
    this.#openMergeKey = key ?? null;
    this.#redo.length = 0;
    this.#emit("commit", label);
    return true;
  }

  /** Close the current merge group so the next commit starts a new undo step.
   * Tools call this on pointer-up. */
  endMerge(): void {
    this.#openMergeKey = null;
  }

  /** Change the selection without creating an undo step. The next command's
   * `before` snapshot carries the new selection, so undo still restores it. */
  select(ids: readonly string[]): void {
    const same =
      ids.length === this.#state.selection.length &&
      ids.every((id, i) => this.#state.selection[i] === id);
    if (same) return;
    this.#state = { ...this.#state, selection: [...ids] };
    this.#openMergeKey = null;
    this.#emit("select", "Select");
  }

  get canUndo(): boolean {
    return this.#undo.length > 0;
  }

  get canRedo(): boolean {
    return this.#redo.length > 0;
  }

  /** Most recent first — what the Undo split-button's arrow shows. */
  undoLabels(): string[] {
    return this.#undo.map((e) => e.label).reverse();
  }

  redoLabels(): string[] {
    return this.#redo.map((e) => e.label).reverse();
  }

  undo(): boolean {
    const entry = this.#undo.pop();
    if (entry === undefined) return false;
    this.#redo.push(entry);
    this.#state = entry.before;
    this.#openMergeKey = null;
    this.#emit("undo", entry.label);
    return true;
  }

  redo(): boolean {
    const entry = this.#redo.pop();
    if (entry === undefined) return false;
    this.#undo.push(entry);
    this.#state = entry.after;
    this.#openMergeKey = null;
    this.#emit("redo", entry.label);
    return true;
  }

  /** Replace the whole state — opening a file. Clears the history, because
   * undoing across an Open would be meaningless. */
  load(state: EditorState): void {
    this.#state = state;
    // A just-opened document is not dirty, and there is nothing behind it to
    // undo to.
    this.#savedState = state;
    this.#undo.length = 0;
    this.#redo.length = 0;
    this.#openMergeKey = null;
    this.#emit("load", "Open");
  }

  markSaved(): void {
    this.#savedState = this.#state;
  }

  /** States are immutable, so identity against the last saved state is an
   * exact dirty test — including "undone back to how it was saved". */
  get isDirty(): boolean {
    return this.#state !== this.#savedState;
  }
}

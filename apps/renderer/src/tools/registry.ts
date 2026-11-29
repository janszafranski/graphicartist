import type { App } from "../app.js";
import { allToolIds } from "../spec.js";
import { makePanTool, makeRotateTool, makeZoomTool } from "./navigate.js";
import { makePointerTool } from "./pointer.js";
import { makeEllipseTool, makeLineTool, makeRectTool } from "./shapes.js";
import type { Tool } from "./types.js";

/** A tool that does nothing yet: it still drives the context toolbar and the
 * hint bar, so picking it shows exactly what it will offer. */
const makeStubTool = (id: string, label: string): Tool => ({
  id,
  hint: () => `${label} — not implemented yet. Its controls are shown above.`,
  cursor: () => "not-allowed",
});

export const buildToolRegistry = (labels: ReadonlyMap<string, string>): Map<string, Tool> => {
  const tools = new Map<string, Tool>();
  const add = (tool: Tool): void => {
    tools.set(tool.id, tool);
  };

  add(makePointerTool());
  add(makeRotateTool());
  add(makePanTool());
  add(makeZoomTool());
  add(makeRectTool("square", false));
  add(makeRectTool("rounded-square", true));
  add(makeEllipseTool());
  add(makeLineTool());

  // Everything else on the Drawing toolbar gets a stub, so no tool button is
  // dead and the context toolbar framework is exercised across all 32 rows.
  for (const id of allToolIds()) {
    if (!tools.has(id)) add(makeStubTool(id, labels.get(id) ?? id));
  }
  return tools;
};

export const toolOrFallback = (tools: ReadonlyMap<string, Tool>, app: App): Tool => {
  const tool = tools.get(app.activeTool);
  if (tool !== undefined) return tool;
  return tools.get("pointer") ?? makeStubTool("pointer", "Pointer");
};

export type { Tool };

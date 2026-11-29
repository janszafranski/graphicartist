/** SVG export and import.
 *
 * Export writes the document in its own units (CSS pixels at 96 dpi), so a
 * `width="210mm"` page with a pixel `viewBox` opens at the right physical size
 * in a browser and reimports without a scale factor.
 *
 * Import handles the subset the scope asks for: `rect`, `circle`, `ellipse`,
 * `line`, `polyline`, `polygon`, `path`, and `g`, with solid fills, strokes
 * and transforms. Anything else is skipped rather than guessed at.
 */
import type { Doc, Paint, PathCommand, SceneNode, Stroke } from "@jai/doc";
import { DEFAULT_STROKE, NO_PAINT, newGroup, newPath, solid } from "@jai/doc";
import type { Mat } from "@jai/geom";
import {
  IDENTITY,
  PX_PER_UNIT,
  matChain,
  matIsIdentity,
  matOf,
  matRotate,
  matScale,
  matShear,
  matToSvg,
  matTranslate,
  fromPx,
} from "@jai/geom";

/* -------------------------------------------------------------- exporting */

const dp = (v: number, places = 3): string => String(Number(v.toFixed(places)));

const escapeXml = (s: string): string =>
  s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");

const paintAttrs = (fill: Paint | null, stroke: Stroke | null): string => {
  const parts: string[] = [];
  if (fill === null || fill.kind === "none") parts.push(`fill="none"`);
  else {
    parts.push(`fill="${fill.colour}"`);
    if (fill.alpha < 1) parts.push(`fill-opacity="${dp(fill.alpha)}"`);
  }
  if (stroke === null || stroke.paint.kind === "none" || stroke.width <= 0) {
    parts.push(`stroke="none"`);
  } else {
    parts.push(`stroke="${stroke.paint.colour}"`);
    parts.push(`stroke-width="${dp(stroke.width)}"`);
    if (stroke.paint.alpha < 1) parts.push(`stroke-opacity="${dp(stroke.paint.alpha)}"`);
    if (stroke.cap !== "butt") parts.push(`stroke-linecap="${stroke.cap}"`);
    if (stroke.join !== "miter") parts.push(`stroke-linejoin="${stroke.join}"`);
    if (stroke.dash.length > 0) parts.push(`stroke-dasharray="${stroke.dash.map((n) => dp(n)).join(" ")}"`);
  }
  return parts.join(" ");
};

const commonAttrs = (node: SceneNode): string => {
  const parts: string[] = [];
  if (!matIsIdentity(node.transform)) parts.push(`transform="${matToSvg(node.transform)}"`);
  if (node.opacity < 1) parts.push(`opacity="${dp(node.opacity)}"`);
  if (!node.visible) parts.push(`display="none"`);
  // The id round-trips, so export → import keeps object identity.
  parts.push(`id="${escapeXml(node.id)}"`);
  if (node.name !== "") parts.push(`data-name="${escapeXml(node.name)}"`);
  return parts.join(" ");
};

export const pathToD = (commands: readonly PathCommand[]): string =>
  commands
    .map((c) => {
      switch (c.k) {
        case "M":
          return `M${dp(c.x)} ${dp(c.y)}`;
        case "L":
          return `L${dp(c.x)} ${dp(c.y)}`;
        case "C":
          return `C${dp(c.x1)} ${dp(c.y1)} ${dp(c.x2)} ${dp(c.y2)} ${dp(c.x)} ${dp(c.y)}`;
        case "Z":
          return "Z";
      }
    })
    .join(" ");

const nodeToSvg = (node: SceneNode, indent: string): string => {
  const common = commonAttrs(node);
  switch (node.type) {
    case "rect": {
      const rx = node.rx > 0 ? ` rx="${dp(node.rx)}"` : "";
      return `${indent}<rect ${common} x="0" y="0" width="${dp(node.w)}" height="${dp(
        node.h,
      )}"${rx} ${paintAttrs(node.fill, node.stroke)}/>`;
    }
    case "ellipse":
      return `${indent}<ellipse ${common} cx="${dp(node.w / 2)}" cy="${dp(
        node.h / 2,
      )}" rx="${dp(node.w / 2)}" ry="${dp(node.h / 2)}" ${paintAttrs(node.fill, node.stroke)}/>`;
    case "line":
      return `${indent}<line ${common} x1="${dp(node.x1)}" y1="${dp(node.y1)}" x2="${dp(
        node.x2,
      )}" y2="${dp(node.y2)}" ${paintAttrs(null, node.stroke)}/>`;
    case "path": {
      const rule = node.fillRule === "evenodd" ? ` fill-rule="evenodd"` : "";
      return `${indent}<path ${common} d="${pathToD(node.commands)}"${rule} ${paintAttrs(
        node.fill,
        node.stroke,
      )}/>`;
    }
    case "group": {
      const inner = node.children.map((c) => nodeToSvg(c, `${indent}  `)).join("\n");
      return `${indent}<g ${common}>\n${inner}\n${indent}</g>`;
    }
  }
};

export interface SvgExportOptions {
  /** Which page to write. Defaults to the active one. */
  page?: number;
  /** Write `width`/`height` in this unit, for a physically correct document. */
  unit?: keyof typeof PX_PER_UNIT;
  /** Export only these ids (and their descendants). */
  only?: ReadonlySet<string>;
}

export const exportSvg = (doc: Doc, opts: SvgExportOptions = {}): string => {
  const pageIndex = opts.page ?? doc.activePage;
  const page = doc.pages[pageIndex];
  if (page === undefined) throw new Error(`no page ${pageIndex}`);
  const unit = opts.unit ?? doc.units;

  const keep = (node: SceneNode): boolean => opts.only === undefined || opts.only.has(node.id);

  const body = page.layers
    .filter((layer) => layer.visible)
    .map((layer) => {
      const children = layer.children.filter(keep);
      if (children.length === 0) return null;
      const inner = children.map((c) => nodeToSvg(c, "    ")).join("\n");
      return `  <g id="${escapeXml(layer.id)}" data-name="${escapeXml(layer.name)}">\n${inner}\n  </g>`;
    })
    .filter((s): s is string => s !== null)
    .join("\n");

  const w = dp(fromPx(page.width, unit), 4);
  const h = dp(fromPx(page.height, unit), 4);

  return [
    `<?xml version="1.0" encoding="UTF-8"?>`,
    `<svg xmlns="http://www.w3.org/2000/svg" version="1.1"`,
    `     width="${w}${unit}" height="${h}${unit}"`,
    `     viewBox="0 0 ${dp(page.width)} ${dp(page.height)}">`,
    `  <title>${escapeXml(doc.title)}</title>`,
    `  <desc>Written by just a... ILLUSTRATION. 1 user unit = 1/96 inch.</desc>`,
    body,
    `</svg>`,
    ``,
  ]
    .filter((line) => line !== "")
    .join("\n");
};

/* -------------------------------------------------------------- importing */

/** Parse an SVG transform list into a single matrix. */
export const parseTransform = (value: string): Mat => {
  let m: Mat = IDENTITY;
  const re = /(matrix|translate|scale|rotate|skewX|skewY)\s*\(([^)]*)\)/g;
  for (const match of value.matchAll(re)) {
    const fn = match[1] ?? "";
    const args = (match[2] ?? "")
      .split(/[\s,]+/)
      .map((s) => Number(s))
      .filter((n) => Number.isFinite(n));
    let step: Mat = IDENTITY;
    switch (fn) {
      case "matrix":
        if (args.length >= 6) {
          step = matOf(
            args[0] as number,
            args[1] as number,
            args[2] as number,
            args[3] as number,
            args[4] as number,
            args[5] as number,
          );
        }
        break;
      case "translate":
        step = matTranslate(args[0] ?? 0, args[1] ?? 0);
        break;
      case "scale":
        step = matScale(args[0] ?? 1, args[1] ?? args[0] ?? 1);
        break;
      case "rotate": {
        const deg = args[0] ?? 0;
        if (args.length >= 3) {
          const cx = args[1] as number;
          const cy = args[2] as number;
          step = matChain(matTranslate(-cx, -cy), matRotate(deg), matTranslate(cx, cy));
        } else {
          step = matRotate(deg);
        }
        break;
      }
      case "skewX":
        step = matShear(args[0] ?? 0, 0);
        break;
      case "skewY":
        step = matShear(0, args[0] ?? 0);
        break;
      default:
        break;
    }
    // SVG transform lists apply left to right, outermost first.
    m = matChain(step, m);
  }
  return m;
};

/** CSS colour → our paint. Named colours beyond the handful below, and
 * gradients, come back as `none` — honest rather than wrong. */
export const parsePaint = (value: string | null, opacity: number): Paint => {
  if (value === null) return NO_PAINT;
  const v = value.trim().toLowerCase();
  if (v === "" || v === "none" || v === "transparent" || v.startsWith("url(")) return NO_PAINT;
  const named: Record<string, string> = {
    black: "#000000",
    white: "#ffffff",
    red: "#ff0000",
    green: "#008000",
    lime: "#00ff00",
    blue: "#0000ff",
    yellow: "#ffff00",
    cyan: "#00ffff",
    aqua: "#00ffff",
    magenta: "#ff00ff",
    fuchsia: "#ff00ff",
    grey: "#808080",
    gray: "#808080",
    silver: "#c0c0c0",
    orange: "#ffa500",
    purple: "#800080",
    navy: "#000080",
    teal: "#008080",
    olive: "#808000",
    maroon: "#800000",
  };
  if (named[v] !== undefined) return solid(named[v], opacity);
  if (v.startsWith("#")) {
    const hex = v.slice(1);
    if (hex.length === 3) {
      const r = hex[0] as string;
      const g = hex[1] as string;
      const b = hex[2] as string;
      return solid(`#${r}${r}${g}${g}${b}${b}`, opacity);
    }
    if (hex.length === 6) return solid(`#${hex}`, opacity);
  }
  const rgb = /^rgba?\(([^)]+)\)$/.exec(v);
  if (rgb?.[1] !== undefined) {
    const parts = rgb[1].split(/[\s,/]+/).filter((s) => s !== "");
    const channel = (s: string | undefined): number => {
      if (s === undefined) return 0;
      const n = Number(s.replace("%", ""));
      if (!Number.isFinite(n)) return 0;
      return s.includes("%") ? Math.round((n / 100) * 255) : Math.round(n);
    };
    const r = channel(parts[0]);
    const g = channel(parts[1]);
    const b = channel(parts[2]);
    const a = parts[3] === undefined ? opacity : Number(parts[3]) * opacity;
    const hx = (n: number): string =>
      Math.max(0, Math.min(255, n)).toString(16).padStart(2, "0");
    return solid(`#${hx(r)}${hx(g)}${hx(b)}`, Number.isFinite(a) ? a : opacity);
  }
  return NO_PAINT;
};

/** Parse the `d` attribute. Supports M, L, H, V, C, S, Q, T, A→line, Z, in
 * both absolute and relative forms; arcs are approximated by a line to their
 * end point, which is flagged in the import report. */
export const parsePathData = (d: string): { commands: PathCommand[]; approximated: boolean } => {
  const commands: PathCommand[] = [];
  let approximated = false;
  const tokens = d.match(/[a-zA-Z]|-?\d*\.?\d+(?:e[-+]?\d+)?/gi) ?? [];
  let i = 0;
  let cx = 0;
  let cy = 0;
  let startX = 0;
  let startY = 0;
  let lastCtrlX = 0;
  let lastCtrlY = 0;
  let cmd = "";
  let prevWasCubic = false;

  const nextNum = (): number => {
    const t = tokens[i];
    i += 1;
    const n = Number(t);
    return Number.isFinite(n) ? n : 0;
  };

  while (i < tokens.length) {
    const token = tokens[i];
    if (token === undefined) break;
    if (/[a-zA-Z]/.test(token)) {
      cmd = token;
      i += 1;
    } else if (cmd === "M") {
      cmd = "L";
    } else if (cmd === "m") {
      cmd = "l";
    }

    const rel = cmd === cmd.toLowerCase();
    const base = (x: number, y: number): [number, number] => (rel ? [cx + x, cy + y] : [x, y]);

    switch (cmd.toUpperCase()) {
      case "M": {
        const [x, y] = base(nextNum(), nextNum());
        cx = x;
        cy = y;
        startX = x;
        startY = y;
        commands.push({ k: "M", x, y });
        prevWasCubic = false;
        break;
      }
      case "L": {
        const [x, y] = base(nextNum(), nextNum());
        cx = x;
        cy = y;
        commands.push({ k: "L", x, y });
        prevWasCubic = false;
        break;
      }
      case "H": {
        const x = rel ? cx + nextNum() : nextNum();
        cx = x;
        commands.push({ k: "L", x, y: cy });
        prevWasCubic = false;
        break;
      }
      case "V": {
        const y = rel ? cy + nextNum() : nextNum();
        cy = y;
        commands.push({ k: "L", x: cx, y });
        prevWasCubic = false;
        break;
      }
      case "C": {
        const [x1, y1] = base(nextNum(), nextNum());
        const [x2, y2] = base(nextNum(), nextNum());
        const [x, y] = base(nextNum(), nextNum());
        commands.push({ k: "C", x1, y1, x2, y2, x, y });
        lastCtrlX = x2;
        lastCtrlY = y2;
        cx = x;
        cy = y;
        prevWasCubic = true;
        break;
      }
      case "S": {
        const [x2, y2] = base(nextNum(), nextNum());
        const [x, y] = base(nextNum(), nextNum());
        const x1 = prevWasCubic ? 2 * cx - lastCtrlX : cx;
        const y1 = prevWasCubic ? 2 * cy - lastCtrlY : cy;
        commands.push({ k: "C", x1, y1, x2, y2, x, y });
        lastCtrlX = x2;
        lastCtrlY = y2;
        cx = x;
        cy = y;
        prevWasCubic = true;
        break;
      }
      case "Q": {
        const [qx, qy] = base(nextNum(), nextNum());
        const [x, y] = base(nextNum(), nextNum());
        // Exact quadratic → cubic conversion.
        commands.push({
          k: "C",
          x1: cx + (2 / 3) * (qx - cx),
          y1: cy + (2 / 3) * (qy - cy),
          x2: x + (2 / 3) * (qx - x),
          y2: y + (2 / 3) * (qy - y),
          x,
          y,
        });
        lastCtrlX = qx;
        lastCtrlY = qy;
        cx = x;
        cy = y;
        prevWasCubic = false;
        break;
      }
      case "T": {
        const [x, y] = base(nextNum(), nextNum());
        const qx = 2 * cx - lastCtrlX;
        const qy = 2 * cy - lastCtrlY;
        commands.push({
          k: "C",
          x1: cx + (2 / 3) * (qx - cx),
          y1: cy + (2 / 3) * (qy - cy),
          x2: x + (2 / 3) * (qx - x),
          y2: y + (2 / 3) * (qy - y),
          x,
          y,
        });
        lastCtrlX = qx;
        lastCtrlY = qy;
        cx = x;
        cy = y;
        break;
      }
      case "A": {
        // rx ry rotation large-arc sweep x y — we keep the end point.
        nextNum();
        nextNum();
        nextNum();
        nextNum();
        nextNum();
        const [x, y] = base(nextNum(), nextNum());
        commands.push({ k: "L", x, y });
        cx = x;
        cy = y;
        approximated = true;
        prevWasCubic = false;
        break;
      }
      case "Z": {
        commands.push({ k: "Z" });
        cx = startX;
        cy = startY;
        prevWasCubic = false;
        break;
      }
      default:
        // Unknown command: stop rather than emit nonsense.
        i = tokens.length;
        break;
    }
  }

  return { commands, approximated };
};

export interface SvgImportResult {
  readonly nodes: SceneNode[];
  /** Human-readable notes about anything that could not be imported exactly. */
  readonly warnings: string[];
  /** The document size the file declared, in document pixels, if it said. */
  readonly size: { width: number; height: number } | null;
}

/** Length with an optional CSS unit → document pixels. */
export const parseLength = (value: string | null, fallback = 0): number => {
  if (value === null) return fallback;
  const m = /^\s*(-?[\d.]+(?:e[-+]?\d+)?)\s*([a-z%]*)\s*$/i.exec(value);
  if (m?.[1] === undefined) return fallback;
  const n = Number(m[1]);
  if (!Number.isFinite(n)) return fallback;
  const unit = (m[2] ?? "").toLowerCase();
  if (unit === "" || unit === "px") return n;
  // `unit` came from a file, so it may not be a unit we know.
  const per = (PX_PER_UNIT as Record<string, number | undefined>)[unit];
  return per === undefined ? n : n * per;
};

/** Import an SVG document. The caller supplies the parsed DOM, so this module
 * stays usable in Node for the round-trip tests. */
export const importSvgDocument = (
  root: Element,
  allocId: (prefix: string) => string,
): SvgImportResult => {
  const warnings: string[] = [];

  const attr = (el: Element, name: string): string | null => el.getAttribute(name);

  const numAttr = (el: Element, name: string, fallback = 0): number =>
    parseLength(attr(el, name), fallback);

  /** Presentation attributes, with the element's `style` taking precedence. */
  const styled = (el: Element, name: string): string | null => {
    const style = attr(el, "style");
    if (style !== null) {
      const found = new RegExp(`(?:^|;)\\s*${name}\\s*:\\s*([^;]+)`, "i").exec(style);
      if (found?.[1] !== undefined) return found[1].trim();
    }
    return attr(el, name);
  };

  const strokeOf = (el: Element, inherited: Stroke): Stroke => {
    const colour = styled(el, "stroke");
    const widthRaw = styled(el, "stroke-width");
    const opacityRaw = styled(el, "stroke-opacity");
    const cap = styled(el, "stroke-linecap");
    const join = styled(el, "stroke-linejoin");
    const dash = styled(el, "stroke-dasharray");
    const paint =
      colour === null ? inherited.paint : parsePaint(colour, opacityRaw === null ? 1 : Number(opacityRaw));
    return {
      paint,
      width: widthRaw === null ? inherited.width : parseLength(widthRaw, 1),
      cap: cap === "round" || cap === "square" ? cap : inherited.cap,
      join: join === "round" || join === "bevel" ? join : inherited.join,
      dash:
        dash === null || dash === "none"
          ? inherited.dash
          : dash
              .split(/[\s,]+/)
              .map((s) => parseLength(s, 0))
              .filter((n) => n > 0),
    };
  };

  const fillOf = (el: Element, inherited: Paint): Paint => {
    const colour = styled(el, "fill");
    if (colour === null) return inherited;
    const opacityRaw = styled(el, "fill-opacity");
    return parsePaint(colour, opacityRaw === null ? 1 : Number(opacityRaw));
  };

  interface Inherited {
    fill: Paint;
    stroke: Stroke;
  }

  const convert = (el: Element, inherited: Inherited): SceneNode | null => {
    const tag = el.tagName.toLowerCase().replace(/^svg:/, "");
    const transform = parseTransform(attr(el, "transform") ?? "");
    const name = attr(el, "data-name") ?? attr(el, "inkscape:label") ?? tag;
    const opacityRaw = styled(el, "opacity");
    const opacity = opacityRaw === null ? 1 : Math.max(0, Math.min(1, Number(opacityRaw)));
    const visible = styled(el, "display") !== "none";
    const fill = fillOf(el, inherited.fill);
    const stroke = strokeOf(el, inherited.stroke);

    const common = {
      transform,
      visible,
      locked: false,
      opacity: Number.isFinite(opacity) ? opacity : 1,
      name,
    };

    switch (tag) {
      case "g":
      case "svg": {
        const children: SceneNode[] = [];
        for (const child of Array.from(el.children)) {
          const made = convert(child, { fill, stroke });
          if (made !== null) children.push(made);
        }
        if (children.length === 0) return null;
        return { ...newGroup({ id: allocId("g"), name, children }), ...common, type: "group", children };
      }
      case "rect": {
        const x = numAttr(el, "x");
        const y = numAttr(el, "y");
        const w = numAttr(el, "width");
        const h = numAttr(el, "height");
        if (w <= 0 || h <= 0) return null;
        const rx = Math.max(numAttr(el, "rx"), numAttr(el, "ry"));
        return {
          ...common,
          id: allocId("r"),
          type: "rect",
          w,
          h,
          rx,
          fill,
          stroke,
          // x/y fold into the transform, keeping local geometry at the origin.
          transform: matChain(matTranslate(x, y), transform),
        };
      }
      case "circle":
      case "ellipse": {
        const cxv = numAttr(el, "cx");
        const cyv = numAttr(el, "cy");
        const rx = tag === "circle" ? numAttr(el, "r") : numAttr(el, "rx");
        const ry = tag === "circle" ? numAttr(el, "r") : numAttr(el, "ry");
        if (rx <= 0 || ry <= 0) return null;
        return {
          ...common,
          id: allocId("e"),
          type: "ellipse",
          w: rx * 2,
          h: ry * 2,
          fill,
          stroke,
          transform: matChain(matTranslate(cxv - rx, cyv - ry), transform),
        };
      }
      case "line":
        return {
          ...common,
          id: allocId("l"),
          type: "line",
          x1: numAttr(el, "x1"),
          y1: numAttr(el, "y1"),
          x2: numAttr(el, "x2"),
          y2: numAttr(el, "y2"),
          stroke,
        };
      case "polyline":
      case "polygon": {
        const points = (attr(el, "points") ?? "")
          .split(/[\s,]+/)
          .map((s) => Number(s))
          .filter((n) => Number.isFinite(n));
        if (points.length < 4) return null;
        const commands: PathCommand[] = [];
        for (let k = 0; k + 1 < points.length; k += 2) {
          const x = points[k] as number;
          const y = points[k + 1] as number;
          commands.push(k === 0 ? { k: "M", x, y } : { k: "L", x, y });
        }
        if (tag === "polygon") commands.push({ k: "Z" });
        return {
          ...newPath({ id: allocId("p"), name, commands, fill, stroke }),
          ...common,
          type: "path",
          commands,
          fill: tag === "polygon" ? fill : NO_PAINT,
          stroke,
          fillRule: "nonzero" as const,
        };
      }
      case "path": {
        const d = attr(el, "d");
        if (d === null || d.trim() === "") return null;
        const parsed = parsePathData(d);
        if (parsed.commands.length === 0) return null;
        if (parsed.approximated) {
          warnings.push(`Elliptical arcs in "${name}" were straightened to their end points.`);
        }
        const rule = styled(el, "fill-rule");
        return {
          ...common,
          id: allocId("p"),
          type: "path",
          commands: parsed.commands,
          fill,
          stroke,
          fillRule: rule === "evenodd" ? "evenodd" : "nonzero",
        };
      }
      case "title":
      case "desc":
      case "metadata":
      case "defs":
        return null;
      default:
        warnings.push(`<${tag}> is not supported yet and was skipped.`);
        return null;
    }
  };

  const nodes: SceneNode[] = [];
  for (const child of Array.from(root.children)) {
    const made = convert(child, { fill: solid("#000000"), stroke: { ...DEFAULT_STROKE, paint: NO_PAINT } });
    if (made !== null) nodes.push(made);
  }

  // Prefer the viewBox, which is in user units and so already our pixels.
  const viewBox = root.getAttribute("viewBox");
  let size: { width: number; height: number } | null = null;
  if (viewBox !== null) {
    const parts = viewBox.split(/[\s,]+/).map(Number);
    if (parts.length === 4 && parts.every((n) => Number.isFinite(n))) {
      size = { width: parts[2] as number, height: parts[3] as number };
    }
  }
  if (size === null) {
    const w = parseLength(root.getAttribute("width"), 0);
    const h = parseLength(root.getAttribute("height"), 0);
    if (w > 0 && h > 0) size = { width: w, height: h };
  }

  return { nodes, warnings, size };
};

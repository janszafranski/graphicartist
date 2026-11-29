import js from "@eslint/js";
import globals from "globals";
import tseslint from "typescript-eslint";

export default tseslint.config(
  {
    ignores: [
      "**/dist/**",
      "**/dist-types/**",
      "**/out/**",
      "**/node_modules/**",
      "mockups/standalone/**",
      "assets/icons/**",
    ],
  },
  js.configs.recommended,
  ...tseslint.configs.strictTypeChecked,
  {
    files: ["**/*.ts"],
    languageOptions: {
      parserOptions: {
        projectService: {
          // Config files sit outside every package's `include`.
          allowDefaultProject: ["vitest.config.ts"],
          defaultProject: "tsconfig.scripts.json",
        },
        tsconfigRootDir: import.meta.dirname,
      },
    },
    rules: {
      // Event handlers are overwhelmingly `() => doSomething()`; demanding a
      // block around every one buys nothing and hides the real signal.
      "@typescript-eslint/no-confusing-void-expression": [
        "error",
        { ignoreArrowShorthand: true },
      ],
      // The document model is plain data; `interface` vs `type` is a style call
      // we make per file, not a lint failure.
      "@typescript-eslint/consistent-type-definitions": "off",
      "@typescript-eslint/no-non-null-assertion": "error",
      "@typescript-eslint/consistent-type-imports": "error",
      "@typescript-eslint/restrict-template-expressions": [
        "error",
        { allowNumber: true, allowBoolean: true },
      ],
    },
  },
  {
    files: ["**/*.test.ts"],
    rules: {
      "@typescript-eslint/no-unsafe-assignment": "off",
      "@typescript-eslint/no-unsafe-argument": "off",
    },
  },
  // Build scripts are plain ESM JavaScript: lint them, but without the rules
  // that need a TypeScript program behind them.
  {
    files: ["**/*.mjs", "**/*.js"],
    ...tseslint.configs.disableTypeChecked,
  },
  {
    files: ["**/*.mjs", "**/*.js"],
    languageOptions: {
      globals: { ...globals.node },
    },
    rules: {
      "@typescript-eslint/no-unused-vars": "off",
    },
  },
);

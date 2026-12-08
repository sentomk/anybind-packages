import type {
  Sandbox as NativeSandbox,
  evalCode as nativeEvalCode,
} from "./build/quickjs";

export type EvalOptions = Parameters<NativeSandbox["eval"]>[1];
export type SandboxOptions = ConstructorParameters<typeof NativeSandbox>[0];

export interface Sandbox extends NativeSandbox {
  evalAsync(code: string, options?: EvalOptions): Promise<unknown>;
}

export declare const Sandbox: {
  new (options?: SandboxOptions): Sandbox;
};

export declare const evalCode: typeof nativeEvalCode;

export declare function evalCodeAsync(
  code: string,
  sandboxOptions?: SandboxOptions,
  evalOptions?: EvalOptions,
): Promise<unknown>;

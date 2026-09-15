// 版本选项编码：镜像来源（本地/远程）+ 版本号，单条与批量更新弹窗共用
// （"l/<版本>" 本地镜像、"r/<版本>" 远程镜像）

export const encodeVersionOption = (
  isLocal: boolean,
  version: string,
): string => `${isLocal ? "l" : "r"}/${version}`;

export interface ParsedVersionOption {
  isLocal: boolean;
  version: string;
}

export function parseVersionOption(value: string): ParsedVersionOption | null {
  if (
    value.length < 3 ||
    (value[0] !== "l" && value[0] !== "r") ||
    value[1] !== "/"
  ) {
    return null;
  }
  return { isLocal: value[0] === "l", version: value.slice(2) };
}

import type { ContainerInfo } from "../types/container";

export const NECESSI_CONTAINER_PREFIX = "necessi_";

/**
 * 解析 necessi 容器名："necessi_<工位名>_<版本>" -> { workstationName, version }。
 * 按前缀后最后一个 "_" 切分，兼容工位名含下划线；不匹配时返回 null。
 */
export function parseNecessiContainerName(
  name: string,
): { workstationName: string; version: string } | null {
  if (!name.startsWith(NECESSI_CONTAINER_PREFIX)) {
    return null;
  }
  const rest = name.slice(NECESSI_CONTAINER_PREFIX.length);
  const idx = rest.lastIndexOf("_");
  if (idx < 0) {
    return null;
  }
  return { workstationName: rest.slice(0, idx), version: rest.slice(idx + 1) };
}

/** "necessi_ws1_1.0.0" -> "1.0.0"；不匹配返回 ""（沿用旧 gRPC 分支工具语义） */
export function extractVersionFromContainerName(name?: string | null): string {
  return name ? (parseNecessiContainerName(name)?.version ?? "") : "";
}

/** 在容器上报列表中按工位名精确匹配容器（容器名解析后比较，避免前缀歧义） */
export function findContainerForWorkstation(
  containers: ContainerInfo[] | undefined,
  workstationName: string,
): ContainerInfo | undefined {
  if (!containers) {
    return undefined;
  }
  return containers.find(
    (container) =>
      parseNecessiContainerName(container.name)?.workstationName ===
      workstationName,
  );
}

/** 按工位名索引容器列表：每个容器名只解析一次，替代逐单元格线性查找 */
export function indexContainersByWorkstation(
  containers: ContainerInfo[] | undefined,
): Map<string, ContainerInfo> {
  const index = new Map<string, ContainerInfo>();
  for (const container of containers ?? []) {
    const parsed = parseNecessiContainerName(container.name);
    if (parsed) {
      index.set(parsed.workstationName, container);
    }
  }
  return index;
}

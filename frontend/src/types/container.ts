export const ContainerStatus = {
  CREATED: 1,
  RESTARTING: 2,
  RUNNING: 3,
  REMOVING: 4,
  PAUSED: 5,
  EXITED: 6,
  DEAD: 7,
  UNSPECIFIED: 0,
} as const;

export function ConvertToContainerStatus(num: number) {
  switch (num) {
    case 1:
      return "created";
    case 2:
      return "restarting";
    case 3:
      return "running";
    case 4:
      return "removing";
    case 5:
      return "paused";
    case 6:
      return "exited";
    case 7:
      return "dead";
    default:
      return "unspecified";
  }
}

export type ContainerStatus =
  (typeof ContainerStatus)[keyof typeof ContainerStatus];

export function hasContainer(
  container?: ContainerInfo | null,
): container is ContainerInfo {
  return container != null && container.status !== ContainerStatus.UNSPECIFIED;
}

export const NetworkMode = {
  BRIDGE: 1,
  HOST: 2,
  NONE: 3,
} as const;

export interface ContainerInfo {
  id: string;
  name: string;
  image?: string; // No longer persisted in MongoDB; may be empty
  status: ContainerStatus;
}

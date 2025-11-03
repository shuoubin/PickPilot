export const ServerStatus = {
  ONLINE: 1,
  OFFLINE: 2,
} as const;

export function ConvertToServerStatus(num: number) {
  switch (num) {
    case 1:
      return "online";
    case 2:
      return "offline";
    default:
      return "unspecified";
  }
}

export type ServerStatus = (typeof ServerStatus)[keyof typeof ServerStatus];

export interface ServerInfo {
  id: string;
  name: string;
  ip: string;
  port: number;
  status: ServerStatus;
  description: string;
}

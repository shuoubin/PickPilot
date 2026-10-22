export const DeviceType = {
  UNSPECIFIED: 0,
  NECESSI_ARM: 1, // 机械臂
  SERVER: 2, // 服务器
} as const;

export type DeviceType = (typeof DeviceType)[keyof typeof DeviceType];

export function deviceTypeLabel(deviceType: DeviceType): string {
  switch (deviceType) {
    case DeviceType.NECESSI_ARM:
      return "机械臂";
    case DeviceType.SERVER:
      return "服务器";
    default:
      return "未知";
  }
}

export interface DeviceInfo {
  id: string;
  device_name: string;
  device_type: DeviceType;
  ek_pub_sha: string; // 服务器设备的 sha256(ek.pub)（机械臂为空）
  ek_pub: string; // 服务器设备的 ek.pub，base64(SPKI DER)（机械臂为空）
  necessi_fanuc_id: string; // 机械臂设备的 Controller ID（服务器为空）
  site_id: string;
  site_name: string; // 冗余快照，随场地改名级联
  updated_at?: string;
}

export interface GetDeviceResponse {
  devices: DeviceInfo[];
}

export interface CreateDeviceRequest {
  device_name: string;
  device_type: DeviceType;
  /** 服务器设备必填（与 ek_pub_sha 一同作录入核对） */
  ek_pub?: string;
  ek_pub_sha?: string;
  /** 机械臂设备必填 */
  necessi_fanuc_id?: string;
  site_id: string;
}

export interface CreateDeviceResponse {
  id: string;
  message?: string;
}

export interface UpdateDeviceRequest {
  id: string;
  device_name?: string;
  device_type?: DeviceType;
  ek_pub?: string;
  ek_pub_sha?: string;
  necessi_fanuc_id?: string;
  site_id?: string;
}

export interface UpdateDeviceResponse {
  message?: string;
}

export interface DeleteDeviceRequest {
  id: string;
}

export interface DeleteDeviceResponse {
  message?: string;
}

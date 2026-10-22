import type {
  CreateDeviceRequest,
  CreateDeviceResponse,
  DeleteDeviceRequest,
  DeleteDeviceResponse,
  GetDeviceResponse,
  UpdateDeviceRequest,
  UpdateDeviceResponse,
} from "../types/device";
import { getJson, postJson } from "./client";

export const getDevices = (): Promise<GetDeviceResponse> =>
  getJson("/api/devices", { fallbackMessage: "获取设备列表失败" });

export const createDevice = (
  request: CreateDeviceRequest,
): Promise<CreateDeviceResponse> =>
  postJson("/api/device", request, { fallbackMessage: "创建设备失败" });

export const updateDevice = (
  request: UpdateDeviceRequest,
): Promise<UpdateDeviceResponse> =>
  postJson("/api/device/update", request, { fallbackMessage: "更新设备失败" });

export const deleteDevice = (
  request: DeleteDeviceRequest,
): Promise<DeleteDeviceResponse> =>
  postJson("/api/device/delete", request, { fallbackMessage: "删除设备失败" });

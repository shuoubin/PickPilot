import type {
  CreateUserRequest,
  CreateUserResponse,
  DeleteUserRequest,
  DeleteUserResponse,
  GetCurrentUserResponse,
  ListUsersResponse,
  LoginRequest,
  LoginResponse,
  UpdateUserRequest,
  UpdateUserResponse,
} from "../types/user";
import { fetchWithAuth } from "./authStorage";

async function parseJsonResponse<T>(response: Response): Promise<T> {
  const text = await response.text();
  if (!text) {
    throw new Error(`请求失败 (${response.status})`);
  }
  try {
    return JSON.parse(text) as T;
  } catch {
    if (response.status === 404) {
      throw new Error("登录接口不存在，请确认后端已更新并重启");
    }
    throw new Error(text || `请求失败 (${response.status})`);
  }
}

export const login = async (request: LoginRequest): Promise<LoginResponse> => {
  const response = await fetch("/api/auth/login", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = await parseJsonResponse<LoginResponse>(response);
  if (!response.ok) {
    throw new Error(data.message || "登录失败");
  }
  return data;
};

export const getCurrentUser = async (): Promise<GetCurrentUserResponse> => {
  const response = await fetchWithAuth("/api/auth/me");
  if (!response.ok) {
    throw new Error("获取当前用户失败");
  }
  return response.json() as Promise<GetCurrentUserResponse>;
};

export const listUsers = async (): Promise<ListUsersResponse> => {
  const response = await fetchWithAuth("/api/users");
  if (!response.ok) {
    throw new Error("获取用户列表失败");
  }
  return response.json() as Promise<ListUsersResponse>;
};

export const createUser = async (
  request: CreateUserRequest,
): Promise<CreateUserResponse> => {
  const response = await fetchWithAuth("/api/user", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as CreateUserResponse;
  if (!response.ok) {
    throw new Error(data.message || "创建用户失败");
  }
  return data;
};

export const updateUser = async (
  request: UpdateUserRequest,
): Promise<UpdateUserResponse> => {
  const response = await fetchWithAuth("/api/user/update", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as UpdateUserResponse;
  if (!response.ok) {
    throw new Error(data.message || "更新用户失败");
  }
  return data;
};

export const deleteUser = async (
  request: DeleteUserRequest,
): Promise<DeleteUserResponse> => {
  const response = await fetchWithAuth("/api/user/delete", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as DeleteUserResponse;
  if (!response.ok) {
    throw new Error(data.message || "删除用户失败");
  }
  return data;
};

const AUTH_TOKEN_KEY = "greenseer_auth_token";

export function getAuthToken(): string | null {
  return localStorage.getItem(AUTH_TOKEN_KEY);
}

export function setAuthToken(token: string): void {
  localStorage.setItem(AUTH_TOKEN_KEY, token);
}

export function clearAuthToken(): void {
  localStorage.removeItem(AUTH_TOKEN_KEY);
}

type UnauthorizedHandler = () => void;

let unauthorizedHandler: UnauthorizedHandler | null = null;

export function setUnauthorizedHandler(handler: UnauthorizedHandler): void {
  unauthorizedHandler = handler;
}

interface RequestOptions {
  /** 后端未返回 message 时的兜底文案（原各 API 的硬编码文案） */
  fallbackMessage?: string;
  /** 仅 login 使用：404 且响应体不是 JSON 时的提示 */
  notFoundMessage?: string;
  /** 允许成功响应（如 204 NO_CONTENT）无响应体时返回 undefined */
  emptyBodyOk?: boolean;
  /** 响应头检查回调（如 X-Auth-Cookie），抛出则请求以该错误拒绝 */
  onResponse?: (response: Response) => void;
}

// 统一请求层：自动附带 Bearer token、401 触发全局登出、
// 解析 JSON（容忍空/非 JSON 响应体），失败时优先使用后端 message。
export async function request<T>(
  path: string,
  init?: RequestInit,
  options?: RequestOptions,
): Promise<T> {
  const token = getAuthToken();
  const headers = new Headers(init?.headers);
  if (token) {
    headers.set("Authorization", `Bearer ${token}`);
  }

  const response = await fetch(path, { ...init, headers });
  if (response.status === 401 && unauthorizedHandler) {
    unauthorizedHandler();
  }
  options?.onResponse?.(response);

  const text = await response.text();
  let data: unknown = null;
  if (text) {
    try {
      data = JSON.parse(text) as unknown;
    } catch {
      // 非 JSON 响应体按无数据处理（错误路径由 status + 兜底文案覆盖）
      data = null;
    }
  }

  if (!response.ok) {
    const serverMessage = (data as { message?: string } | null)?.message;
    if (serverMessage) {
      throw new Error(serverMessage);
    }
    if (response.status === 404 && data === null && options?.notFoundMessage) {
      throw new Error(options.notFoundMessage);
    }
    throw new Error(
      options?.fallbackMessage ?? `请求失败 (${response.status})`,
    );
  }

  if (data === null) {
    if (options?.emptyBodyOk) {
      return undefined as T;
    }
    throw new Error(`请求失败 (${response.status})`);
  }
  return data as T;
}

export function getJson<T>(path: string, options?: RequestOptions): Promise<T> {
  return request<T>(path, undefined, options);
}

export function postJson<T>(
  path: string,
  body: unknown,
  options?: RequestOptions,
): Promise<T> {
  return request<T>(
    path,
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
    },
    options,
  );
}

/** POST 且后端成功可能无响应体（如删除接口），空响应归一化为 {} */
export async function postJsonOrEmpty<T>(
  path: string,
  body: unknown,
  options?: RequestOptions,
): Promise<T> {
  return ((await postJson<T>(path, body, { emptyBodyOk: true, ...options })) ??
    {}) as T;
}

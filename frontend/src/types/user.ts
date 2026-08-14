export const UserRole = {
  UNSPECIFIED: 0,
  ADMIN: 1,
  SITE: 2,
} as const;

export type UserRole = (typeof UserRole)[keyof typeof UserRole];

export interface UserInfo {
  id: string;
  username: string;
  role: UserRole;
  site_id?: string;
  site_name?: string;
  created_at?: string;
}

export interface LoginRequest {
  username: string;
  password: string;
}

export interface LoginResponse {
  token: string;
  user: UserInfo;
  message?: string;
}

export interface GetCurrentUserResponse {
  user: UserInfo;
}

export interface CreateUserRequest {
  username: string;
  password: string;
  role: UserRole;
  site_id?: string;
}

export interface CreateUserResponse {
  id: string;
  message?: string;
}

export interface ListUsersResponse {
  users: UserInfo[];
}

export interface UpdateUserRequest {
  id: string;
  password?: string;
  role?: UserRole;
  site_id?: string;
}

export interface UpdateUserResponse {
  message?: string;
}

export interface DeleteUserRequest {
  id: string;
}

export interface DeleteUserResponse {
  message?: string;
}

export function roleLabel(role: UserRole): string {
  switch (role) {
    case UserRole.ADMIN:
      return "管理员";
    case UserRole.SITE:
      return "场地用户";
    default:
      return "未知";
  }
}

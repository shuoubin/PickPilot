import React, { useCallback, useEffect, useMemo, useState } from "react";
import { Spin } from "antd";
import { getCurrentUser, login as loginApi } from "../api/authAPI";
import {
  clearAuthToken,
  getAuthToken,
  setAuthToken,
  setUnauthorizedHandler,
} from "../api/authStorage";
import type { LoginRequest } from "../types/user";
import { UserRole } from "../types/user";
import { AuthContext, type AuthContextValue } from "./AuthContext";

export const AuthProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const [user, setUser] = useState<AuthContextValue["user"]>(null);
  const [isInitializing, setIsInitializing] = useState(true);

  const logout = useCallback(() => {
    clearAuthToken();
    setUser(null);
  }, []);

  const restoreSession = useCallback(async () => {
    const token = getAuthToken();
    if (!token) {
      setUser(null);
      setIsInitializing(false);
      return;
    }

    try {
      const response = await getCurrentUser();
      setUser(response.user);
    } catch {
      clearAuthToken();
      setUser(null);
    } finally {
      setIsInitializing(false);
    }
  }, []);

  useEffect(() => {
    setUnauthorizedHandler(logout);
    void restoreSession();
  }, [logout, restoreSession]);

  const login = useCallback(async (request: LoginRequest) => {
    const response = await loginApi(request);
    setAuthToken(response.token);
    setUser(response.user);
  }, []);

  const value = useMemo<AuthContextValue>(
    () => ({
      user,
      isAuthenticated: user != null,
      isAdmin: user?.role === UserRole.ADMIN,
      canWrite: user?.role === UserRole.ADMIN,
      canControlContainers: user != null,
      login,
      logout,
    }),
    [login, logout, user],
  );

  if (isInitializing) {
    return (
      <div
        style={{
          minHeight: "100vh",
          display: "flex",
          alignItems: "center",
          justifyContent: "center",
        }}
      >
        <Spin size="large" />
      </div>
    );
  }

  return <AuthContext.Provider value={value}>{children}</AuthContext.Provider>;
};

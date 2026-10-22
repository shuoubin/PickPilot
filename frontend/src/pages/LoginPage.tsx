import React, { useState } from "react";
import { Alert, Button, Form, Input, Typography } from "antd";
import {
  LockOutlined,
  SafetyCertificateOutlined,
  UserOutlined,
} from "@ant-design/icons";
import { useAuth } from "../context/AuthContext";
import { LOGO_SRC } from "../utils/assets";
import "./LoginPage.css";

const LoginPage: React.FC = () => {
  const { login } = useAuth();
  const [form] = Form.useForm();
  const [error, setError] = useState<string | null>(null);
  const [loading, setLoading] = useState(false);

  const handleSubmit = async (values: {
    username: string;
    password: string;
  }) => {
    setError(null);
    setLoading(true);
    try {
      await login(values);
    } catch (err) {
      setError(err instanceof Error ? err.message : "登录失败");
    } finally {
      setLoading(false);
    }
  };

  return (
    <div className="login-page">
      <div className="login-card">
        <div className="login-card__logo">
          <img src={LOGO_SRC} alt="Greenseer" />
        </div>
        <Typography.Title level={2} className="login-card__title">
          欢迎登录
        </Typography.Title>
        <Typography.Text type="secondary" className="login-card__subtitle">
          请使用您的账号登录 Greenseer 控制平台
        </Typography.Text>

        {error ? (
          <Alert
            message={error}
            type="error"
            showIcon
            style={{ marginBottom: 20 }}
          />
        ) : null}

        <Form
          form={form}
          layout="vertical"
          size="large"
          requiredMark={false}
          onFinish={handleSubmit}
        >
          <Form.Item
            label="用户名"
            name="username"
            rules={[{ required: true, message: "请输入用户名" }]}
          >
            <Input
              autoFocus
              prefix={<UserOutlined />}
              placeholder="请输入用户名"
              autoComplete="username"
            />
          </Form.Item>
          <Form.Item
            label="密码"
            name="password"
            rules={[{ required: true, message: "请输入密码" }]}
          >
            <Input.Password
              prefix={<LockOutlined />}
              placeholder="请输入密码"
              autoComplete="current-password"
            />
          </Form.Item>
          <Button
            className="login-card__submit"
            type="primary"
            htmlType="submit"
            size="large"
            block
            loading={loading}
          >
            登录
          </Button>
        </Form>

        <div className="login-card__hint">
          <SafetyCertificateOutlined />
          <span>账号由管理员统一分配</span>
        </div>
      </div>
    </div>
  );
};

export default LoginPage;

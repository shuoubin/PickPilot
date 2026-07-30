"use client";
import React, { useState } from "react";
import {
  Alert,
  Button,
  Form,
  Input,
  Modal,
  Popconfirm,
  Select,
  Space,
  Table,
  message,
} from "antd";
import type { TableColumnsType } from "antd";
import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query";
import { createUser, deleteUser, listUsers, updateUser } from "../api/authAPI";
import { getSites } from "../api/MonitorAPI";
import type { UserInfo } from "../types/user";
import { UserRole, roleLabel } from "../types/user";

const UserManagementComponent: React.FC = () => {
  const queryClient = useQueryClient();
  const [createOpen, setCreateOpen] = useState(false);
  const [resetUser, setResetUser] = useState<UserInfo | null>(null);
  const [createForm] = Form.useForm();
  const [resetForm] = Form.useForm();

  const { data, isPending, error } = useQuery({
    queryKey: ["users"],
    queryFn: listUsers,
  });

  const { data: siteData } = useQuery({
    queryKey: ["sites"],
    queryFn: getSites,
  });

  const createRole = Form.useWatch("role", createForm);

  const createMutation = useMutation({
    mutationFn: createUser,
    onSuccess: () => {
      message.success("用户创建成功");
      setCreateOpen(false);
      createForm.resetFields();
      void queryClient.invalidateQueries({ queryKey: ["users"] });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const resetMutation = useMutation({
    mutationFn: updateUser,
    onSuccess: () => {
      message.success("密码已更新");
      setResetUser(null);
      resetForm.resetFields();
    },
    onError: (err: Error) => message.error(err.message),
  });

  const deleteMutation = useMutation({
    mutationFn: deleteUser,
    onSuccess: () => {
      message.success("用户已删除");
      void queryClient.invalidateQueries({ queryKey: ["users"] });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const columns: TableColumnsType<UserInfo> = [
    { title: "用户名", dataIndex: "username", key: "username" },
    {
      title: "角色",
      dataIndex: "role",
      key: "role",
      render: (role: UserRole) => roleLabel(role),
    },
    {
      title: "绑定场地",
      key: "site_name",
      render: (_: unknown, record) => record.site_name || "-",
    },
    {
      title: "创建时间",
      dataIndex: "created_at",
      key: "created_at",
      render: (value?: string) => value || "-",
    },
    {
      title: "操作",
      key: "action",
      render: (_: unknown, record) => (
        <Space>
          <Button size="small" onClick={() => setResetUser(record)}>
            重置密码
          </Button>
          <Popconfirm
            title="确认删除该用户？"
            onConfirm={() => deleteMutation.mutate({ id: record.id })}
          >
            <Button size="small" danger loading={deleteMutation.isPending}>
              删除
            </Button>
          </Popconfirm>
        </Space>
      ),
    },
  ];

  if (error) {
    return (
      <Alert
        type="error"
        showIcon
        message={"加载用户列表失败: " + error.message}
      />
    );
  }

  return (
    <>
      <div style={{ marginBottom: 16 }}>
        <Button type="primary" onClick={() => setCreateOpen(true)}>
          新建用户
        </Button>
      </div>
      <Table<UserInfo>
        rowKey="id"
        loading={isPending}
        columns={columns}
        dataSource={data?.users ?? []}
        pagination={false}
      />

      <Modal
        title="新建用户"
        open={createOpen}
        onCancel={() => setCreateOpen(false)}
        onOk={() => {
          createForm.submit();
        }}
        confirmLoading={createMutation.isPending}
        destroyOnClose
      >
        <Form
          form={createForm}
          layout="vertical"
          onFinish={(values) => {
            createMutation.mutate({
              username: values.username,
              password: values.password,
              role: values.role,
              site_id:
                values.role === UserRole.SITE ? values.site_id : undefined,
            });
          }}
        >
          <Form.Item
            label="用户名"
            name="username"
            rules={[{ required: true, message: "请输入用户名" }]}
          >
            <Input />
          </Form.Item>
          <Form.Item
            label="密码"
            name="password"
            rules={[{ required: true, message: "请输入密码" }]}
          >
            <Input.Password />
          </Form.Item>
          <Form.Item
            label="角色"
            name="role"
            rules={[{ required: true, message: "请选择角色" }]}
          >
            <Select
              options={[
                { value: UserRole.ADMIN, label: roleLabel(UserRole.ADMIN) },
                { value: UserRole.SITE, label: roleLabel(UserRole.SITE) },
              ]}
            />
          </Form.Item>
          {createRole === UserRole.SITE ? (
            <Form.Item
              label="绑定场地"
              name="site_id"
              rules={[{ required: true, message: "请选择场地" }]}
            >
              <Select
                showSearch
                optionFilterProp="label"
                options={(siteData?.sites ?? []).map((site) => ({
                  value: site.id,
                  label: site.site_name,
                }))}
              />
            </Form.Item>
          ) : null}
        </Form>
      </Modal>

      <Modal
        title={`重置密码 - ${resetUser?.username ?? ""}`}
        open={resetUser != null}
        onCancel={() => setResetUser(null)}
        onOk={() => resetForm.submit()}
        confirmLoading={resetMutation.isPending}
        destroyOnClose
      >
        <Form
          form={resetForm}
          layout="vertical"
          onFinish={(values) => {
            if (!resetUser) {
              return;
            }
            resetMutation.mutate({
              id: resetUser.id,
              password: values.password,
            });
          }}
        >
          <Form.Item
            label="新密码"
            name="password"
            rules={[{ required: true, message: "请输入新密码" }]}
          >
            <Input.Password />
          </Form.Item>
        </Form>
      </Modal>
    </>
  );
};

export default UserManagementComponent;

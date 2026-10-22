import React, { useState } from "react";
import {
  Button,
  Card,
  Form,
  Input,
  Modal,
  Popconfirm,
  Select,
  Space,
  Table,
} from "antd";
import type { TableColumnsType } from "antd";
import { useQuery } from "@tanstack/react-query";
import { createUser, deleteUser, listUsers, updateUser } from "../api/authApi";
import { queryKeys } from "../api/queryKeys";
import ListErrorAlert from "../components/ListErrorAlert";
import SiteSelect from "../components/SiteSelect";
import { useApiMutation } from "../hooks/useApiMutation";
import { orDash } from "../utils/format";
import type { UserInfo } from "../types/user";
import { UserRole, roleLabel } from "../types/user";

const ROLE_OPTIONS = [UserRole.ADMIN, UserRole.SITE].map((role) => ({
  value: role,
  label: roleLabel(role),
}));

const UserManagementPage: React.FC = () => {
  const [createOpen, setCreateOpen] = useState(false);
  const [resetUser, setResetUser] = useState<UserInfo | null>(null);
  const [createForm] = Form.useForm();
  const [resetForm] = Form.useForm();

  const { data, isPending, error } = useQuery({
    queryKey: queryKeys.users,
    queryFn: listUsers,
  });

  const createRole = Form.useWatch("role", createForm);

  const createMutation = useApiMutation({
    mutationFn: createUser,
    successMessage: "用户创建成功",
    invalidateKeys: queryKeys.users,
    onSuccess: () => {
      setCreateOpen(false);
      createForm.resetFields();
    },
  });

  const resetMutation = useApiMutation({
    mutationFn: updateUser,
    successMessage: "密码已更新",
    onSuccess: () => {
      setResetUser(null);
      resetForm.resetFields();
    },
  });

  const deleteMutation = useApiMutation({
    mutationFn: deleteUser,
    successMessage: "用户已删除",
    invalidateKeys: queryKeys.users,
  });

  const openReset = (user: UserInfo) => {
    resetForm.resetFields();
    setResetUser(user);
  };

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
      render: (_, record) => orDash(record.site_name),
    },
    {
      title: "创建时间",
      dataIndex: "created_at",
      key: "created_at",
      render: orDash,
    },
    {
      title: "操作",
      key: "action",
      render: (_, record) => (
        <Space>
          <Button size="small" onClick={() => openReset(record)}>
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
    return <ListErrorAlert prefix="加载用户列表失败" error={error} />;
  }

  return (
    <>
      <Card
        title="用户管理"
        extra={
          <Button type="primary" onClick={() => setCreateOpen(true)}>
            新建用户
          </Button>
        }
      >
        <Table<UserInfo>
          rowKey="id"
          loading={isPending}
          columns={columns}
          dataSource={data?.users ?? []}
          pagination={false}
        />
      </Card>

      <Modal
        title="新建用户"
        open={createOpen}
        onCancel={() => setCreateOpen(false)}
        onOk={() => {
          createForm.submit();
        }}
        confirmLoading={createMutation.isPending}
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
            <Select options={ROLE_OPTIONS} />
          </Form.Item>
          {createRole === UserRole.SITE ? (
            <Form.Item
              label="绑定场地"
              name="site_id"
              rules={[{ required: true, message: "请选择场地" }]}
            >
              <SiteSelect />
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

export default UserManagementPage;

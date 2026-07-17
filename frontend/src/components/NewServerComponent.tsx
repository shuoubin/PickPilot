"use client";
import React, { useState } from "react";
import { PlusOutlined } from "@ant-design/icons";
import { Alert, Button, Drawer, Form, Input, Space, message } from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { createServer } from "../api/MonitorAPI";
import type { CreateServerRequest } from "../types/server";

const validateIpv4 = (_: unknown, value: string | undefined) => {
  if (!value) {
    return Promise.resolve();
  }
  const parts = value.split(".");
  if (parts.length !== 4) {
    return Promise.reject(new Error("请输入合法的IPv4地址"));
  }
  const isValid = parts.every((part) => {
    if (!/^\d+$/.test(part)) {
      return false;
    }
    const num = Number(part);
    return num >= 0 && num <= 255;
  });
  return isValid
    ? Promise.resolve()
    : Promise.reject(new Error("请输入合法的IPv4地址"));
};

const NewServerComponent: React.FC = () => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);
  const [form] = Form.useForm();
  const mutation = useMutation({
    mutationFn: createServer,
    onSuccess: () => {
      message.success("创建服务器成功");
    },
    onError: (error) => {
      console.error("创建服务器失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["serverData"] }),
  });

  const showDrawer = () => {
    setOpen(true);
  };

  const onClose = () => {
    setOpen(false);
  };

  const handleSubmit = async () => {
    try {
      const values = await form.validateFields();
      const req: CreateServerRequest = {
        name: values.name,
        vip: values.vip,
        ip: values.ip,
      };
      if (values.description) {
        req.description = values.description;
      }
      mutation.mutate(req);
    } catch (error) {
      console.error("验证失败" + error);
    }
  };

  return (
    <>
      <Button
        type="primary"
        onClick={showDrawer}
        icon={<PlusOutlined />}
        loading={mutation.isPending}
      >
        添加
      </Button>
      <Drawer
        title="添加一个服务器"
        size="large"
        onClose={onClose}
        open={open}
        styles={{
          body: {
            paddingBottom: 80,
          },
        }}
        extra={
          <Space>
            <Button onClick={handleSubmit} type="primary">
              确定
            </Button>
          </Space>
        }
        footer={
          mutation.isError ? (
            <Alert
              message="Error"
              description={mutation.error.message}
              type="error"
              closable
              showIcon
            ></Alert>
          ) : (
            <></>
          )
        }
      >
        <Form form={form} layout="vertical">
          <Form.Item
            name="name"
            label="名称"
            rules={[{ required: true, message: "请输入服务器名称" }]}
          >
            <Input placeholder="请输入服务器名称" />
          </Form.Item>
          <Form.Item
            name="ip"
            label="IP"
            rules={[
              { required: true, message: "请输入IP地址" },
              { validator: validateIpv4 },
            ]}
          >
            <Input placeholder="请输入IP地址" />
          </Form.Item>
          <Form.Item
            name="vip"
            label="VIP"
            rules={[
              { required: true, message: "请输入VIP地址" },
              { validator: validateIpv4 },
            ]}
          >
            <Input placeholder="请输入VIP地址" />
          </Form.Item>
          <Form.Item name="description" label="描述">
            <Input placeholder="请输入服务器描述（可选）" />
          </Form.Item>
        </Form>
      </Drawer>
    </>
  );
};

export default NewServerComponent;

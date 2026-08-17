import { Button, Drawer, Form, Input } from "antd";
import { createServer } from "../api/serverApi";
import { queryKeys } from "../api/queryKeys";
import { useApiMutation } from "../hooks/useApiMutation";
import SiteSelect from "./SiteSelect";

interface CreateServerFormValues {
  name: string;
  ip: string;
  site_id: string;
  description?: string;
}

const validateIpv4 = (_rule: unknown, value: string): Promise<void> => {
  const ipv4Pattern =
    /^((25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)$/;
  if (!value || ipv4Pattern.test(value)) {
    return Promise.resolve();
  }
  return Promise.reject(new Error("请输入有效的IPv4地址"));
};

interface CreateServerDrawerProps {
  open: boolean;
  onClose: () => void;
}

export default function CreateServerDrawer({
  open,
  onClose,
}: CreateServerDrawerProps) {
  const [form] = Form.useForm<CreateServerFormValues>();

  const createMutation = useApiMutation({
    mutationFn: createServer,
    successMessage: "服务器创建成功",
    invalidateKeys: queryKeys.servers,
    onSuccess: () => {
      onClose();
      form.resetFields();
    },
  });

  return (
    <Drawer
      title="添加服务器"
      width={420}
      open={open}
      onClose={onClose}
      destroyOnClose
    >
      <Form
        form={form}
        layout="vertical"
        onFinish={(values: CreateServerFormValues) =>
          createMutation.mutate({
            ...values,
            description: values.description ?? "",
          })
        }
      >
        <Form.Item
          label="名称"
          name="name"
          rules={[{ required: true, message: "请输入服务器名称" }]}
        >
          <Input />
        </Form.Item>
        <Form.Item
          label="IP"
          name="ip"
          rules={[
            { required: true, message: "请输入IP地址" },
            { validator: validateIpv4 },
          ]}
        >
          <Input />
        </Form.Item>
        <Form.Item
          label="场地"
          name="site_id"
          rules={[{ required: true, message: "请选择场地" }]}
        >
          <SiteSelect withRegionDetail />
        </Form.Item>
        <Form.Item label="描述" name="description">
          <Input.TextArea rows={2} />
        </Form.Item>
        <Button
          type="primary"
          htmlType="submit"
          loading={createMutation.isPending}
        >
          提交
        </Button>
      </Form>
    </Drawer>
  );
}
